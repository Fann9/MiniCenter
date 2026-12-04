/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "lvgl.h"

typedef struct {
    lv_obj_t *bar;
    lv_obj_t *value;
} lcd_volume_page_t;

lv_obj_t *lcd_volume_page_create(lcd_volume_page_t *page);
void lcd_volume_page_update(lcd_volume_page_t *page);
