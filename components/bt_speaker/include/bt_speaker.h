/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define BT_SPEAKER_TEXT_BYTES 241
#define BT_SPEAKER_TRACK_BYTES 121

typedef struct {
    bool connected;
    bool playing;
    bool position_known;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint32_t track_generation;
    uint32_t seek_generation;
    char text[BT_SPEAKER_TEXT_BYTES];
    char title[BT_SPEAKER_TRACK_BYTES];
    char artist[BT_SPEAKER_TRACK_BYTES];
} bt_speaker_playback_t;

typedef enum {
    BT_SPEAKER_PREVIOUS_TRACK,
    BT_SPEAKER_NEXT_TRACK,
    BT_SPEAKER_TOGGLE_PLAYBACK,
} bt_speaker_control_t;

esp_err_t bt_speaker_start(void);
void bt_speaker_notify_volume_changed(void);
esp_err_t bt_speaker_request_metadata(void);
esp_err_t bt_speaker_report_metadata(void);
esp_err_t bt_speaker_request_title(void);
esp_err_t bt_speaker_request_progress(void);
esp_err_t bt_speaker_send_control(bt_speaker_control_t control);
bt_speaker_playback_t bt_speaker_get_playback(void);
