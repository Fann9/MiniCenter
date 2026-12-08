/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>
#include "esp_err.h"

#define BT_SPEAKER_TEXT_BYTES 241

typedef struct {
    bool connected;
    bool playing;
    char text[BT_SPEAKER_TEXT_BYTES];
} bt_speaker_playback_t;

esp_err_t bt_speaker_start(void);
void bt_speaker_notify_volume_changed(void);
esp_err_t bt_speaker_request_metadata(void);
esp_err_t bt_speaker_request_title(void);
bt_speaker_playback_t bt_speaker_get_playback(void);
