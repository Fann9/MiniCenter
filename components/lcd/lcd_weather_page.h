/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "lvgl.h"
#include "weather.h"

typedef struct {
    lv_obj_t *clock;
    lv_obj_t *temperature;
    lv_obj_t *condition;
    lv_obj_t *forecast[WEATHER_DISPLAY_DAYS];
    uint32_t last_attempt_ms;
    bool requested;
    weather_condition_t displayed_condition;
} lcd_weather_page_t;

lv_obj_t *lcd_weather_page_create(lcd_weather_page_t *page);
void lcd_weather_page_update(lcd_weather_page_t *page);
