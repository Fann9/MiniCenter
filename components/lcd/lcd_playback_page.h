/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "lvgl.h"

enum {
    LCD_AUDIO_OPTION_ANNOUNCEMENT,
    LCD_AUDIO_OPTION_MUSIC,
    LCD_AUDIO_OPTION_COUNT,
    LCD_AUDIO_ROLLER_ROWS = LCD_AUDIO_OPTION_COUNT * 2,
};

lv_obj_t *lcd_playback_page_create(lv_obj_t **roller, uint32_t option);
void lcd_playback_page_select(lv_obj_t *roller, uint32_t option);
