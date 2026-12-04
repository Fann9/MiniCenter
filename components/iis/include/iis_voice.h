/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>

#include "esp_err.h"

#define IIS_AUDIO_VOLUME_MAX 100

typedef struct {
    double temperature_c;
    double humidity_pct;
    double illuminance_lx;
    bool aht20_valid;
    bool bh1750_valid;
} iis_voice_sample_t;

esp_err_t iis_voice_start(void);
esp_err_t iis_voice_request(const iis_voice_sample_t *sample);
esp_err_t iis_music_request(void);
esp_err_t iis_audio_set_volume(int percent);
int iis_audio_get_volume(void);
void iis_audio_step_volume(bool increase);
