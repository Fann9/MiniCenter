/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>
#include <time.h>

#include "esp_err.h"

#define WEATHER_DISPLAY_DAYS 3

typedef enum {
    WEATHER_CONDITION_UNKNOWN,
    WEATHER_CONDITION_OVERCAST,
    WEATHER_CONDITION_SUNNY,
    WEATHER_CONDITION_RAIN,
    WEATHER_CONDITION_CLOUDY,
    WEATHER_CONDITION_FOG,
} weather_condition_t;

typedef struct {
    char date[11];
    int high_c;
    int low_c;
} weather_day_t;

typedef struct {
    bool current_valid;
    int current_c;
    weather_condition_t condition;
    weather_day_t days[WEATHER_DISPLAY_DAYS];
} weather_snapshot_t;

esp_err_t weather_request(void);
void weather_refresh_display(void);
weather_snapshot_t weather_read_snapshot(void);
/* Fuzhou wall time expressed as an epoch for use with gmtime_r, or zero before sync. */
time_t weather_local_time(void);
