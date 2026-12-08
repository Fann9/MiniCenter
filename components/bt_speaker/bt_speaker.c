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

static const char *const TAG = "bt_speaker";
static const char *const DEVICE_NAME = "MiniCenter Speaker";
static unsigned sample_rate;
static unsigned channels;
static bool streaming;
static atomic_bool volume_notification_pending;
static atomic_bool metadata_connected;
static atomic_uint metadata_label;
static atomic_bool metadata_log_requested;
static portMUX_TYPE playback_lock = portMUX_INITIALIZER_UNLOCKED;
static bt_speaker_playback_t playback;

static esp_err_t request_metadata(uint8_t attributes)
{
    if (!atomic_load(&metadata_connected)) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t label = atomic_fetch_add(&metadata_label, 1) % 16;
    return esp_avrc_ct_send_metadata_cmd(label, attributes);
}

esp_err_t bt_speaker_request_metadata(void)
{
    atomic_store(&metadata_log_requested, true);
    const esp_err_t err = request_metadata(ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST | ESP_AVRC_MD_ATTR_ALBUM);
    if (err != ESP_OK) {
        atomic_store(&metadata_log_requested, false);
    }
    return err;
}

esp_err_t bt_speaker_request_title(void)
{
    return request_metadata(ESP_AVRC_MD_ATTR_TITLE);
}

bt_speaker_playback_t bt_speaker_get_playback(void)
{
    taskENTER_CRITICAL(&playback_lock);
    const bt_speaker_playback_t result = playback;
    taskEXIT_CRITICAL(&playback_lock);
    return result;
}

static bool store_title(const uint8_t *source, size_t length)
{
    char title[BT_SPEAKER_TEXT_BYTES];
    size_t copied = length < sizeof(title) ? length : sizeof(title) - 1;
    if (copied < length) {
        while (copied && (source[copied] & 0xc0) == 0x80) {
            --copied;
        }
    }
    memcpy(title, source, copied);
    title[copied] = '\0';

    taskENTER_CRITICAL(&playback_lock);
    const bool changed = strcmp(playback.text, title) != 0;
    if (changed) {
        memcpy(playback.text, title, copied + 1);
    }
    taskEXIT_CRITICAL(&playback_lock);
    return changed;
}

static void on_metadata_event(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *param)
{
    switch (event) {
    case ESP_AVRC_CT_CONNECTION_STATE_EVT:
        atomic_store(&metadata_connected, param->conn_stat.connected);
        if (param->conn_stat.connected) {
            ESP_LOGI(TAG, "AVRCP track metadata connected");
            bt_speaker_request_metadata();
        } else {
            atomic_store(&metadata_log_requested, false);
        }
        break;
    case ESP_AVRC_CT_METADATA_RSP_EVT:
        if (param->meta_rsp.attr_text && param->meta_rsp.attr_length >= 0) {
            bool report = true;
            if (param->meta_rsp.attr_id == ESP_AVRC_MD_ATTR_TITLE) {
                const bool requested = atomic_exchange(&metadata_log_requested, false);
                report = store_title(param->meta_rsp.attr_text, param->meta_rsp.attr_length) || requested;
            }
            if (report) {
                const int length = param->meta_rsp.attr_length < BT_SPEAKER_TEXT_BYTES
                                   ? param->meta_rsp.attr_length : BT_SPEAKER_TEXT_BYTES - 1;
                ESP_LOGI(TAG, "Track metadata %u: %.*s", param->meta_rsp.attr_id, length,
                         (const char *)param->meta_rsp.attr_text);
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
    case ESP_A2D_AUDIO_STATE_EVT:
        streaming = param->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED;
        taskENTER_CRITICAL(&playback_lock);
        playback.playing = streaming;
        taskEXIT_CRITICAL(&playback_lock);
        update_stream();
        ESP_LOGI(TAG, "Bluetooth playback %s", streaming ? "started" : "paused");
        break;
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
