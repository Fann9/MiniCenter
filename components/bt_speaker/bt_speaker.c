/* SPDX-License-Identifier: CC0-1.0 */

#include "bt_speaker.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_a2dp_api.h"
#include "esp_a2dp_legacy_api.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_check.h"
#include "esp_gap_bt_api.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iis_voice.h"
#include "nvs_flash.h"

#define AVRCP_VOLUME_MAX 127
#define TRACK_NOTIFICATION_LABEL 13
#define METADATA_TIMEOUT_MS 1000
#define METADATA_PARTIAL_TIMEOUT_MS 120
#define METADATA_RETRY_MS 200
#define METADATA_BURST_MS 1500
#define TRACK_METADATA_FIELDS (ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST | ESP_AVRC_MD_ATTR_ALBUM)
#define SEEK_THRESHOLD_MS 4000
#define TRACK_START_MS 2500
#define TRACK_DURATION_TOLERANCE_MS 1000
#define TRACK_RESTART_TOLERANCE_MS 1000
#define TRACK_RAPID_RESTART_MS 300
#define TRACK_METADATA_SETTLE_MS 700
#define TRACK_METADATA_WINDOW_MS 5000
#define TRACK_TITLE_CAPTURE_MS 4000
#define TRACK_TITLE_CONFIRM_MS 2000

static const char *const TAG = "bt_speaker";
static const char *const DEVICE_NAME = "MiniCenter Speaker";
static unsigned sample_rate;
static unsigned channels;
static bool streaming;
static atomic_bool volume_notification_pending;
static atomic_bool metadata_connected;
static atomic_uint metadata_label;
static bool track_notifications;
static bool track_change_pending;
static bool track_id_changed;
static bool track_id_known;
static uint8_t last_track_id[8];
static portMUX_TYPE playback_lock = portMUX_INITIALIZER_UNLOCKED;
static bt_speaker_playback_t playback;
static uint32_t position_updated_ms;
static uint32_t lyric_received_ms;
static char track_album[BT_SPEAKER_TRACK_BYTES];
static bool track_metadata_known;
static bool awaiting_track_metadata;
static bool track_boundary_confirmed;
static uint32_t track_change_ms;
static char previous_track_lyric[BT_SPEAKER_TEXT_BYTES];
static bool track_just_confirmed;
static uint32_t track_confirmed_ms;
static uint32_t next_metadata_query;
static struct {
    char title[BT_SPEAKER_TRACK_BYTES];
    char artist[BT_SPEAKER_TRACK_BYTES];
    char album[BT_SPEAKER_TRACK_BYTES];
    uint32_t first_seen_ms;
} title_candidate;
static struct {
    uint8_t requested;
    uint8_t received;
    uint8_t label;
    uint32_t number;
    uint32_t sent_at;
    uint32_t last_field_at;
    uint32_t track_generation;
    char title[BT_SPEAKER_TEXT_BYTES];
    char artist[BT_SPEAKER_TRACK_BYTES];
    char album[BT_SPEAKER_TRACK_BYTES];
} metadata_query;

typedef struct {
    uint32_t query;
    uint8_t received;
    const char *decision;
    bool check_progress;
} metadata_trace_t;

static metadata_trace_t finish_metadata_query(uint32_t now);

static void log_metadata_decision(metadata_trace_t trace)
{
    if (trace.decision) {
        ESP_LOGI(TAG, "AVRCP query=%u fields=0x%02x decision=%s", (unsigned)trace.query, trace.received, trace.decision);
    }
    if (trace.check_progress) {
        bt_speaker_request_progress();
    }
}

static uint8_t next_transaction_label(void)
{
    // The track notification keeps its transaction label until the phone reports a change.
    return atomic_fetch_add(&metadata_label, 1) % TRACK_NOTIFICATION_LABEL;
}

static uint32_t playback_clock_ms(void)
{
    return (uint32_t)xTaskGetTickCount() * portTICK_PERIOD_MS;
}

static uint32_t position_at(const bt_speaker_playback_t *state, uint32_t elapsed_ms)
{
    uint64_t position = state->position_ms;
    if (state->playing && state->position_known) {
        position += elapsed_ms;
    }
    const uint32_t limit = state->duration_ms ? state->duration_ms : UINT32_MAX;
    return position > limit ? limit : (uint32_t)position;
}

esp_err_t bt_speaker_request_metadata(void)
{
    if (!atomic_load(&metadata_connected)) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint32_t now = playback_clock_ms();
    metadata_trace_t timed_out = {0};
    taskENTER_CRITICAL(&playback_lock);
    // Bluedroid delivers individual fields without the request label. Keep only one query in flight.
    // Bluedroid dispatches all fields of one response together. After a partial
    // reply, allow a short quiet interval instead of waiting a full second.
    const bool still_waiting = metadata_query.received ?
        now - metadata_query.last_field_at < METADATA_PARTIAL_TIMEOUT_MS :
        now - metadata_query.sent_at < METADATA_TIMEOUT_MS;
    if (metadata_query.requested && still_waiting) {
        taskEXIT_CRITICAL(&playback_lock);
        return ESP_ERR_NOT_FINISHED;
    }
    if (metadata_query.requested) {
        // Some phones omit artist or album. Process the fields that did arrive before retrying.
        timed_out = finish_metadata_query(now);
    }
    const uint8_t label = next_transaction_label();
    metadata_query.requested = TRACK_METADATA_FIELDS;
    metadata_query.received = 0;
    metadata_query.label = label;
    metadata_query.number = ++next_metadata_query;
    metadata_query.sent_at = now;
    metadata_query.track_generation = playback.track_generation;
    taskEXIT_CRITICAL(&playback_lock);

    const esp_err_t err = esp_avrc_ct_send_metadata_cmd(label, TRACK_METADATA_FIELDS);
    if (err != ESP_OK) {
        taskENTER_CRITICAL(&playback_lock);
        if (metadata_query.label == label && metadata_query.sent_at == now) {
            metadata_query.requested = 0;
        }
        taskEXIT_CRITICAL(&playback_lock);
    }
    log_metadata_decision(timed_out);
    return err;
}

bt_speaker_playback_t bt_speaker_get_playback(void)
{
    const uint32_t now = playback_clock_ms();
    taskENTER_CRITICAL(&playback_lock);
    bt_speaker_playback_t result = playback;
    const uint32_t updated_ms = position_updated_ms;
    // The phone may replace the real title with a lyric before the next regular poll.
    const bool capturing = (!track_metadata_known || awaiting_track_metadata) &&
                           now - track_change_ms < METADATA_BURST_MS;
    const bool confirming = title_candidate.title[0] && now - title_candidate.first_seen_ms < METADATA_BURST_MS;
    result.metadata_retry_due = (capturing || confirming) && now - metadata_query.sent_at >= METADATA_RETRY_MS;
    taskEXIT_CRITICAL(&playback_lock);
    result.position_ms = position_at(&result, playback_clock_ms() - updated_ms);
    return result;
}

esp_err_t bt_speaker_request_progress(void)
{
    if (!atomic_load(&metadata_connected)) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_avrc_ct_send_get_play_status_cmd(next_transaction_label());
}

esp_err_t bt_speaker_send_control(bt_speaker_control_t control)
{
    if (!atomic_load(&metadata_connected)) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_avrc_pt_cmd_t key;
    switch (control) {
    case BT_SPEAKER_PREVIOUS_TRACK:
        key = ESP_AVRC_PT_CMD_BACKWARD;
        break;
    case BT_SPEAKER_NEXT_TRACK:
        key = ESP_AVRC_PT_CMD_FORWARD;
        break;
    case BT_SPEAKER_TOGGLE_PLAYBACK:
        taskENTER_CRITICAL(&playback_lock);
        key = playback.playing ? ESP_AVRC_PT_CMD_PAUSE : ESP_AVRC_PT_CMD_PLAY;
        taskEXIT_CRITICAL(&playback_lock);
        break;
    default:
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_ERROR(esp_avrc_ct_send_passthrough_cmd(next_transaction_label(), key,
                                                        ESP_AVRC_PT_CMD_STATE_PRESSED), TAG, "send AVRCP key press");
    return esp_avrc_ct_send_passthrough_cmd(next_transaction_label(), key, ESP_AVRC_PT_CMD_STATE_RELEASED);
}

static void copy_metadata(char *destination, size_t capacity, const uint8_t *source, size_t length)
{
    size_t copied = length < capacity ? length : capacity - 1;
    if (copied < length) {
        while (copied && (source[copied] & 0xc0) == 0x80) {
            --copied;
        }
    }
    memcpy(destination, source, copied);
    destination[copied] = '\0';
}

static bool waiting_for_track(uint32_t now)
{
    return awaiting_track_metadata && now - track_change_ms < TRACK_METADATA_WINDOW_MS;
}

static void store_lyric(const char *line, const char *short_line, uint32_t now)
{
    if (!line[0] || !strcmp(short_line, playback.title) || !strcmp(line, playback.text)) {
        return;
    }
    if (waiting_for_track(now) && (now - track_change_ms < TRACK_METADATA_SETTLE_MS ||
                                  !strcmp(line, previous_track_lyric))) {
        return;
    }
    strcpy(playback.text, line);
    lyric_received_ms = now;
}

static bool is_lyric_credit(const char *text)
{
    static const char *const credits[] = {
        "作词", "作曲", "编曲", "词", "曲", "演唱", "企划", "统筹", "监制", "出品人",
        "协力", "特别鸣谢", "OP", "SP",
    };
    text += strspn(text, " \t");
    if (strncmp(text, "【", sizeof("【") - 1) == 0) {
        text += sizeof("【") - 1;
    }
    for (size_t i = 0; i < sizeof(credits) / sizeof(credits[0]); ++i) {
        const size_t prefix = strlen(credits[i]);
        if (strncmp(text, credits[i], prefix) == 0) {
            const char *separator = text + prefix;
            separator += strspn(separator, " \t");
            if (*separator == ':' || strncmp(separator, "：", sizeof("：") - 1) == 0 ||
                    strncmp(separator, "︰", sizeof("︰") - 1) == 0) {
                return true;
            }
        }
    }
    return false;
}

static void remember_title(const char *title, const char *artist, const char *album, uint32_t now)
{
    copy_metadata(title_candidate.title, sizeof(title_candidate.title), (const uint8_t *)title, strlen(title));
    strcpy(title_candidate.artist, artist);
    strcpy(title_candidate.album, album);
    title_candidate.first_seen_ms = now;
}

static void publish_track(const char *title, const char *artist, const char *album, uint32_t now)
{
    if (track_metadata_known) {
        ++playback.track_generation;
    }
    track_metadata_known = true;
    track_just_confirmed = true;
    track_confirmed_ms = now;
    strcpy(playback.title, title);
    strcpy(playback.artist, artist);
    strcpy(track_album, album);
    playback.text[0] = '\0';
    title_candidate.title[0] = '\0';
    awaiting_track_metadata = false;
    track_boundary_confirmed = false;
}

// The caller holds playback_lock. Title can contain a live lyric even in a full reply.
static const char *apply_track_metadata(uint32_t now, bool *check_progress)
{
    const char *artist = metadata_query.received & ESP_AVRC_MD_ATTR_ARTIST ? metadata_query.artist : "";
    const char *album = metadata_query.received & ESP_AVRC_MD_ATTR_ALBUM ? metadata_query.album : "";
    const bool artist_changed = playback.artist[0] && artist[0] && strcmp(playback.artist, artist);
    const bool album_changed = track_album[0] && album[0] && strcmp(track_album, album);
    const bool identity_changed = artist_changed || album_changed;
    const bool waiting = waiting_for_track(now);
    // A later response may supply only the artist or album missing from this song.
    if (track_metadata_known && !waiting && !identity_changed) {
        if (!playback.artist[0] && artist[0]) {
            strcpy(playback.artist, artist);
        }
        if (!track_album[0] && album[0]) {
            strcpy(track_album, album);
        }
    }
    if (!(metadata_query.received & ESP_AVRC_MD_ATTR_TITLE)) {
        return "no-title-field";
    }
    char title[BT_SPEAKER_TRACK_BYTES];
    copy_metadata(title, sizeof(title), (const uint8_t *)metadata_query.title, strlen(metadata_query.title));
    if (!title[0]) {
        return "empty-title-field";
    }

    const bool boundary = waiting && track_boundary_confirmed;
    const bool initial = !track_metadata_known;
    const bool credit = is_lyric_credit(metadata_query.title);
    const bool near_start = playback.position_known &&
                            position_at(&playback, now - position_updated_ms) <= TRACK_TITLE_CAPTURE_MS;
    const bool same_title = !strcmp(playback.title, title);
    const bool stale_lyric = waiting && !strcmp(metadata_query.title, previous_track_lyric);
    const bool heading_recent = track_just_confirmed && now - track_confirmed_ms < TRACK_START_MS;
    const bool identity_confirms_boundary = identity_changed && !heading_recent &&
                                            (waiting || (artist_changed && album_changed));
    const bool can_confirm_track = initial || boundary || identity_confirms_boundary;

    if (same_title && artist_changed && !album_changed && !waiting) {
        strcpy(playback.artist, artist);
        return "updated-artist";
    }
    if (same_title && !identity_changed) {
        return "known-title";
    }

    if (stale_lyric) {
        return "previous-lyric";
    }

    // Treat identity changes as evidence of a boundary, never as proof that its title field is a song name.
    if (initial || identity_changed || boundary) {
        const bool same_candidate_identity = title_candidate.title[0] &&
            now - title_candidate.first_seen_ms <= TRACK_TITLE_CONFIRM_MS &&
            (!artist[0] || !title_candidate.artist[0] || !strcmp(title_candidate.artist, artist)) &&
            (!album[0] || !title_candidate.album[0] || !strcmp(title_candidate.album, album));
        const bool capture_window = near_start || !playback.position_known || boundary;
        // Only combine complementary replies when the title repeats or a credit follows it.
        if (same_candidate_identity && (credit || !strcmp(title_candidate.title, title))) {
            if (!artist[0]) {
                artist = title_candidate.artist;
            }
            if (!album[0]) {
                album = title_candidate.album;
            }
        }
        if (credit) {
            if (can_confirm_track && same_candidate_identity && (capture_window || (artist_changed && album_changed))) {
                publish_track(title_candidate.title, artist, album, now);
                store_lyric(metadata_query.title, title, now);
                return "confirmed-before-credit";
            }
            if (can_confirm_track && (initial || boundary || near_start || (artist_changed && album_changed))) {
                publish_track("", artist, album, now);
                store_lyric(metadata_query.title, title, now);
                return "new-track-title-unknown";
            }
        } else if (can_confirm_track && capture_window && same_candidate_identity &&
                   !strcmp(title_candidate.title, title)) {
            publish_track(title, artist, album, now);
            return "confirmed-repeated-title";
        } else if (!same_title && (capture_window || (artist_changed && album_changed))) {
            if (!same_candidate_identity || strcmp(title_candidate.title, title)) {
                remember_title(title, artist, album, now);
                *check_progress = true;
            }
            return "title-candidate";
        } else if (initial && artist[0]) {
            // On a mid-song connection the title field may already be a live lyric.
            publish_track("", artist, album, now);
            store_lyric(metadata_query.title, title, now);
            return "joined-mid-track";
        }
    }
    store_lyric(metadata_query.title, title, now);
    return credit ? "credit-as-lyric" : "lyric-heading-held";
}

static metadata_trace_t finish_metadata_query(uint32_t now)
{
    metadata_trace_t trace = {.query = metadata_query.number, .received = metadata_query.received,
                              .decision = "superseded-query"};
    if (metadata_query.track_generation == playback.track_generation) {
        trace.decision = apply_track_metadata(now, &trace.check_progress);
    }
    metadata_query.requested = 0;
    return trace;
}

static metadata_trace_t store_metadata(uint8_t attribute, const uint8_t *source, size_t length)
{
    char text[BT_SPEAKER_TEXT_BYTES];
    char heading[BT_SPEAKER_TRACK_BYTES];
    copy_metadata(text, sizeof(text), source, length);
    copy_metadata(heading, sizeof(heading), source, length);
    if (!text[strspn(text, " \t\r\n")]) {
        text[0] = '\0';
        heading[0] = '\0';
    }

    const uint32_t now = playback_clock_ms();
    taskENTER_CRITICAL(&playback_lock);
    const uint8_t requested = metadata_query.requested;
    metadata_trace_t trace = {0};
    if (!(requested & attribute)) {
        taskEXIT_CRITICAL(&playback_lock);
        return trace;
    }

    trace.query = metadata_query.number;
    metadata_query.last_field_at = now;
    metadata_query.received |= attribute;
    const bool current_track = metadata_query.track_generation == playback.track_generation;
    if (current_track) {
        if (attribute == ESP_AVRC_MD_ATTR_TITLE) {
            strcpy(metadata_query.title, text);
        } else if (attribute == ESP_AVRC_MD_ATTR_ARTIST) {
            strcpy(metadata_query.artist, heading);
        } else if (attribute == ESP_AVRC_MD_ATTR_ALBUM) {
            strcpy(metadata_query.album, heading);
        }
    }
    if ((metadata_query.received & requested) == requested) {
        trace = finish_metadata_query(now);
    }
    taskEXIT_CRITICAL(&playback_lock);
    return trace;
}

static void reset_track(uint32_t now)
{
    ++playback.track_generation;
    playback.text[0] = '\0';
    playback.title[0] = '\0';
    playback.artist[0] = '\0';
    track_album[0] = '\0';
    title_candidate.title[0] = '\0';
    track_metadata_known = false;
    awaiting_track_metadata = false;
    track_boundary_confirmed = false;
    track_change_ms = now;
    track_just_confirmed = false;
    playback.position_known = false;
    playback.position_ms = 0;
    playback.duration_ms = 0;
}

static void start_track(void)
{
    const uint32_t now = playback_clock_ms();
    taskENTER_CRITICAL(&playback_lock);
    reset_track(now);
    taskEXIT_CRITICAL(&playback_lock);
    bt_speaker_request_metadata();
    bt_speaker_request_progress();
}

static void store_position(const esp_avrc_ct_cb_param_t *param)
{
    const uint32_t received = param->play_status_rsp.song_position;
    const uint32_t duration = param->play_status_rsp.song_length;
    const uint32_t now = playback_clock_ms();
    taskENTER_CRITICAL(&playback_lock);
    const uint32_t expected = position_at(&playback, now - position_updated_ms);
    const bool restarted = playback.position_known && received <= TRACK_START_MS && expected > received &&
                           expected - received >= SEEK_THRESHOLD_MS;
    const bool duration_known = duration && duration != UINT32_MAX;
    const uint32_t duration_diff = playback.duration_ms > duration ? playback.duration_ms - duration :
                                   duration - playback.duration_ms;
    const bool duration_changed = playback.duration_ms && duration_known && duration_diff >= TRACK_DURATION_TOLERANCE_MS;
    // Some players emit track notifications when their lyric text changes.
    const bool new_track_at_start = track_id_changed && received <= TRACK_START_MS &&
                                    expected >= received + TRACK_RESTART_TOLERANCE_MS;
    const bool new_id_at_restart = track_id_changed && received <= TRACK_START_MS &&
                                   (restarted || duration_changed || new_track_at_start);
    const bool rapid_switch = duration_changed && track_change_pending && playback.position_known &&
                              received <= TRACK_START_MS && expected >= received + TRACK_RAPID_RESTART_MS;
    const bool duration_switch = duration_changed && received <= TRACK_TITLE_CAPTURE_MS &&
                                 (!playback.position_known || expected >= received + TRACK_RESTART_TOLERANCE_MS ||
                                  rapid_switch);
    const bool already_updated = track_just_confirmed && now - track_confirmed_ms < TRACK_START_MS;
    // A late status response for the song just confirmed must not unlock its
    // heading. A genuine second switch starts after the previous confirmation.
    const bool switched_again = rapid_switch && now - track_confirmed_ms > received;
    const bool changed_track = track_metadata_known && (!already_updated || switched_again) &&
                               (duration_switch || (track_change_pending && (restarted || new_id_at_restart)));
    track_change_pending = false;
    track_id_changed = false;
    if (changed_track) {
        if (!waiting_for_track(now) || duration_switch || new_id_at_restart) {
            strcpy(previous_track_lyric, playback.text);
            awaiting_track_metadata = true;
            track_boundary_confirmed = false;
            track_change_ms = now;
        }
        // A different duration plus a restart also works for phones reporting a zero track ID.
        track_boundary_confirmed |= new_id_at_restart || duration_switch;
        if (track_boundary_confirmed) {
            // A title can arrive before the status response, especially for two
            // songs on the same album. Only reconsider text first seen since
            // the new track started, and still require a second confirmation.
            if (now - title_candidate.first_seen_ms > received + TRACK_RAPID_RESTART_MS) {
                title_candidate.title[0] = '\0';
            }
            if (!title_candidate.title[0] && playback.text[0] && now - lyric_received_ms <= received &&
                    now - lyric_received_ms <= TRACK_TITLE_CONFIRM_MS && !is_lyric_credit(playback.text)) {
                remember_title(playback.text, "", "", lyric_received_ms);
                previous_track_lyric[0] = '\0';
            }
        }
    } else if (playback.position_known && received != UINT32_MAX &&
            (expected > received ? expected - received : received - expected) >= SEEK_THRESHOLD_MS) {
        ++playback.seek_generation;
    }
    playback.position_known = received != UINT32_MAX;
    playback.position_ms = playback.position_known ? received : 0;
    if (duration_known) {
        playback.duration_ms = duration;
    }
    position_updated_ms = now;
    if (param->play_status_rsp.play_status != ESP_AVRC_PLAYBACK_ERROR) {
        playback.playing = param->play_status_rsp.play_status == ESP_AVRC_PLAYBACK_PLAYING;
    }
    taskEXIT_CRITICAL(&playback_lock);
    if (changed_track) {
        ESP_LOGI(TAG, "AVRCP playback boundary position=%u ms duration=%u ms new_id=%u duration_switch=%u",
                 (unsigned)received, (unsigned)duration, (unsigned)new_id_at_restart, (unsigned)duration_switch);
        bt_speaker_request_metadata();
    }
}

static void queue_track_check(const uint8_t *id)
{
    static const uint8_t no_track[] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    static const uint8_t no_id[sizeof(no_track)];
    if (id && memcmp(id, no_id, sizeof(no_id)) && memcmp(id, no_track, sizeof(no_track))) {
        track_id_changed |= track_id_known && memcmp(last_track_id, id, sizeof(last_track_id));
        memcpy(last_track_id, id, sizeof(last_track_id));
        track_id_known = true;
    }
    track_change_pending = true;
    bt_speaker_request_progress();
}

static void register_track_notification(void)
{
    track_notifications = esp_avrc_ct_send_register_notification_cmd(TRACK_NOTIFICATION_LABEL,
                                                                     ESP_AVRC_RN_TRACK_CHANGE, 0) == ESP_OK;
}

static void on_metadata_event(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *param)
{
    switch (event) {
    case ESP_AVRC_CT_CONNECTION_STATE_EVT:
        atomic_store(&metadata_connected, param->conn_stat.connected);
        track_notifications = false;
        track_change_pending = false;
        track_id_changed = false;
        track_id_known = false;
        taskENTER_CRITICAL(&playback_lock);
        metadata_query.requested = 0;
        taskEXIT_CRITICAL(&playback_lock);
        if (param->conn_stat.connected) {
            ESP_LOGI(TAG, "AVRCP track metadata connected");
            start_track();
            esp_avrc_ct_send_get_rn_capabilities_cmd(next_transaction_label());
        }
        break;
    case ESP_AVRC_CT_METADATA_RSP_EVT:
        if (param->meta_rsp.attr_text && param->meta_rsp.attr_length >= 0) {
            const metadata_trace_t trace = store_metadata(param->meta_rsp.attr_id, param->meta_rsp.attr_text,
                                                          param->meta_rsp.attr_length);
            const int length = param->meta_rsp.attr_length < BT_SPEAKER_TEXT_BYTES
                               ? param->meta_rsp.attr_length : BT_SPEAKER_TEXT_BYTES - 1;
            ESP_LOGI(TAG, "Track metadata %u: %.*s [query=%u bytes=%d%s]", param->meta_rsp.attr_id, length,
                     (const char *)param->meta_rsp.attr_text, (unsigned)trace.query, param->meta_rsp.attr_length,
                     length < param->meta_rsp.attr_length ? ", truncated" : "");
            log_metadata_decision(trace);
        }
        break;
    case ESP_AVRC_CT_PLAY_STATUS_RSP_EVT:
        store_position(param);
        break;
    case ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT:
        if (esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST,
                &param->get_rn_caps_rsp.evt_set, ESP_AVRC_RN_TRACK_CHANGE)) {
            register_track_notification();
        }
        break;
    case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
        if (param->change_ntf.event_id == ESP_AVRC_RN_TRACK_CHANGE) {
            queue_track_check(param->change_ntf.event_parameter.elm_id);
            register_track_notification();
        }
        break;
    case ESP_AVRC_CT_PASSTHROUGH_RSP_EVT:
        if (param->psth_rsp.key_state == ESP_AVRC_PT_CMD_STATE_RELEASED) {
            if (param->psth_rsp.rsp_code == ESP_AVRC_RSP_ACCEPT) {
                const bool is_track_key = param->psth_rsp.key_code == ESP_AVRC_PT_CMD_BACKWARD ||
                                          param->psth_rsp.key_code == ESP_AVRC_PT_CMD_FORWARD;
                if (is_track_key && !track_notifications) {
                    queue_track_check(NULL);
                } else {
                    bt_speaker_request_progress();
                }
            } else {
                ESP_LOGW(TAG, "Phone rejected media key 0x%02x (%u)",
                         param->psth_rsp.key_code, param->psth_rsp.rsp_code);
            }
        }
        break;
    default:
        break;
    }
}

static esp_err_t send_volume_notification(esp_avrc_rn_rsp_t response, int percent)
{
    esp_avrc_rn_param_t value = {
        .volume = (percent * AVRCP_VOLUME_MAX + IIS_AUDIO_VOLUME_MAX / 2) / IIS_AUDIO_VOLUME_MAX,
    };
    return esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_VOLUME_CHANGE, response, &value);
}

void bt_speaker_notify_volume_changed(void)
{
    if (atomic_exchange(&volume_notification_pending, false)) {
        const esp_err_t err = send_volume_notification(ESP_AVRC_RN_RSP_CHANGED, iis_audio_get_volume());
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Report AVRCP volume change: %s", esp_err_to_name(err));
        }
    }
}

static void on_avrc_event(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *param)
{
    switch (event) {
    case ESP_AVRC_TG_CONNECTION_STATE_EVT:
        if (param->conn_stat.connected) {
            ESP_LOGI(TAG, "AVRCP phone volume connected");
        } else {
            atomic_store(&volume_notification_pending, false);
        }
        break;
    case ESP_AVRC_TG_SET_ABSOLUTE_VOLUME_CMD_EVT: {
        const int percent = (param->set_abs_vol.volume * IIS_AUDIO_VOLUME_MAX + AVRCP_VOLUME_MAX / 2) / AVRCP_VOLUME_MAX;
        if (iis_audio_set_volume(percent) == ESP_OK) {
            ESP_LOGI(TAG, "Phone set board volume to %d%%", percent);
        }
        break;
    }
    case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:
        if (param->reg_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
            const int percent = iis_audio_get_volume();
            const esp_err_t err = send_volume_notification(ESP_AVRC_RN_RSP_INTERIM, percent);
            atomic_store(&volume_notification_pending, err == ESP_OK);
            if (err == ESP_OK && percent != iis_audio_get_volume()) {
                bt_speaker_notify_volume_changed();
            }
        }
        break;
    default:
        break;
    }
}

static void set_discoverable(bool enabled)
{
    const esp_err_t err = esp_bt_gap_set_scan_mode(enabled ? ESP_BT_CONNECTABLE : ESP_BT_NON_CONNECTABLE,
                                                  enabled ? ESP_BT_GENERAL_DISCOVERABLE : ESP_BT_NON_DISCOVERABLE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Set Bluetooth discovery mode: %s", esp_err_to_name(err));
    }
}

static void on_gap_event(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_BT_GAP_CFM_REQ_EVT:
        esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "Paired with %s", (const char *)param->auth_cmpl.device_name);
        } else {
            ESP_LOGW(TAG, "Bluetooth pairing failed (%d)", param->auth_cmpl.stat);
        }
        break;
    default:
        break;
    }
}

static unsigned sbc_rate(const esp_a2d_mcc_t *codec)
{
    if (codec->type == ESP_A2D_MCT_SBC) {
        switch (codec->cie.sbc_info.samp_freq) {
        case ESP_A2D_SBC_CIE_SF_16K:
            return 16000;
        case ESP_A2D_SBC_CIE_SF_32K:
            return 32000;
        case ESP_A2D_SBC_CIE_SF_44K:
            return 44100;
        case ESP_A2D_SBC_CIE_SF_48K:
            return 48000;
        default:
            break;
        }
    }
    return 0;
}

static void update_stream(void)
{
    const unsigned active_rate = streaming ? sample_rate : 0;
    iis_audio_set_bt_stream(active_rate, active_rate ? channels : 0);
}

static void on_audio_event(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param)
{
    switch (event) {
    case ESP_A2D_PROF_STATE_EVT:
        if (param->a2d_prof_stat.init_state == ESP_A2D_INIT_SUCCESS) {
            set_discoverable(true);
            ESP_LOGI(TAG, "Ready: pair with %s", DEVICE_NAME);
        }
        break;
    case ESP_A2D_CONNECTION_STATE_EVT:
        if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
            taskENTER_CRITICAL(&playback_lock);
            playback.connected = true;
            taskEXIT_CRITICAL(&playback_lock);
            set_discoverable(false);
            ESP_LOGI(TAG, "Bluetooth audio connected");
        } else if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
            taskENTER_CRITICAL(&playback_lock);
            playback = (bt_speaker_playback_t){0};
            taskEXIT_CRITICAL(&playback_lock);
            streaming = false;
            sample_rate = 0;
            update_stream();
            set_discoverable(true);
            ESP_LOGI(TAG, "Bluetooth audio disconnected; ready to pair or reconnect");
        }
        break;
    case ESP_A2D_AUDIO_CFG_EVT: {
        const esp_a2d_mcc_t *codec = &param->audio_cfg.mcc;
        sample_rate = sbc_rate(codec);
        channels = codec->cie.sbc_info.ch_mode == ESP_A2D_SBC_CIE_CH_MODE_MONO ? 1 : 2;
        if (sample_rate) {
            ESP_LOGI(TAG, "SBC format: %u Hz, %u channel(s)", sample_rate, channels);
        } else {
            ESP_LOGW(TAG, "Unsupported A2DP audio configuration");
        }
        update_stream();
        break;
    }
    case ESP_A2D_AUDIO_STATE_EVT: {
        streaming = param->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED;
        const uint32_t now = playback_clock_ms();
        taskENTER_CRITICAL(&playback_lock);
        playback.position_ms = position_at(&playback, now - position_updated_ms);
        position_updated_ms = now;
        playback.playing = streaming;
        taskEXIT_CRITICAL(&playback_lock);
        update_stream();
        ESP_LOGI(TAG, "Bluetooth playback %s", streaming ? "started" : "paused");
        break;
    }
    default:
        break;
    }
}

static void on_decoded_pcm(const uint8_t *data, uint32_t size)
{
    iis_audio_submit_bt_pcm(data, size);
}

esp_err_t bt_speaker_start(void)
{
    ESP_RETURN_ON_ERROR(nvs_flash_init(), TAG, "initialize Bluetooth settings");
    ESP_RETURN_ON_ERROR(esp_bt_controller_mem_release(ESP_BT_MODE_BLE), TAG, "release BLE controller memory");
    esp_bt_controller_config_t controller = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_bt_controller_init(&controller), TAG, "initialize Bluetooth controller");

    esp_err_t ret;
    ESP_GOTO_ON_ERROR(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT), controller_init, TAG, "enable Classic Bluetooth");
    esp_bluedroid_config_t host = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    ESP_GOTO_ON_ERROR(esp_bluedroid_init_with_cfg(&host), controller_enabled, TAG, "initialize Bluedroid");
    ESP_GOTO_ON_ERROR(esp_bluedroid_enable(), host_init, TAG, "enable Bluedroid");
    ESP_GOTO_ON_ERROR(esp_bt_gap_register_callback(on_gap_event), host_enabled, TAG, "register pairing callback");
    esp_bt_io_cap_t io_capability = ESP_BT_IO_CAP_NONE;
    ESP_GOTO_ON_ERROR(esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &io_capability, sizeof(io_capability)),
                      host_enabled, TAG, "configure pairing");
    ESP_GOTO_ON_ERROR(esp_bt_gap_set_device_name(DEVICE_NAME), host_enabled, TAG, "set Bluetooth name");
    const esp_bt_cod_t device_class = {
        .major = ESP_BT_COD_MAJOR_DEV_AV,
        .minor = 5, // Loudspeaker in the Audio/Video device class.
        .service = ESP_BT_COD_SRVC_RENDERING | ESP_BT_COD_SRVC_AUDIO,
    };
    ESP_GOTO_ON_ERROR(esp_bt_gap_set_cod(device_class, ESP_BT_SET_COD_ALL), host_enabled, TAG, "set speaker device class");
    ESP_GOTO_ON_ERROR(esp_avrc_tg_register_callback(on_avrc_event), host_enabled, TAG, "register AVRCP events");
    ESP_GOTO_ON_ERROR(esp_avrc_tg_init(), host_enabled, TAG, "start AVRCP target");
    esp_avrc_rn_evt_cap_mask_t notifications = {0};
    esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &notifications, ESP_AVRC_RN_VOLUME_CHANGE);
    ESP_GOTO_ON_ERROR(esp_avrc_tg_set_rn_evt_cap(&notifications), avrc_enabled, TAG, "enable AVRCP volume control");
    ESP_GOTO_ON_ERROR(esp_avrc_ct_register_callback(on_metadata_event), avrc_enabled, TAG, "register track metadata events");
    ESP_GOTO_ON_ERROR(esp_avrc_ct_init(), avrc_enabled, TAG, "start AVRCP controller");
    ESP_GOTO_ON_ERROR(esp_a2d_register_callback(on_audio_event), controller_profile_enabled, TAG, "register A2DP events");
    ESP_GOTO_ON_ERROR(esp_a2d_sink_init(), controller_profile_enabled, TAG, "start A2DP sink");
    ESP_GOTO_ON_ERROR(esp_a2d_sink_register_data_callback(on_decoded_pcm), a2dp_enabled, TAG, "register decoded PCM");
    return ESP_OK;

a2dp_enabled:
    esp_a2d_sink_deinit();
controller_profile_enabled:
    esp_avrc_ct_deinit();
avrc_enabled:
    esp_avrc_tg_deinit();
host_enabled:
    esp_bluedroid_disable();
host_init:
    esp_bluedroid_deinit();
controller_enabled:
    esp_bt_controller_disable();
controller_init:
    esp_bt_controller_deinit();
    return ret;
}
