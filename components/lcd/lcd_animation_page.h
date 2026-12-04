/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "esp_partition.h"
#include "lvgl.h"

typedef struct {
    lv_obj_t *screen;
    lv_obj_t *viewport;
    lv_obj_t *gif;
    lv_obj_t *message;
    lv_image_dsc_t source;
    esp_partition_mmap_handle_t mapping;
} lcd_animation_page_t;

lv_obj_t *lcd_animation_page_create(lcd_animation_page_t *page);
void lcd_animation_page_start(lcd_animation_page_t *page);
void lcd_animation_page_stop(lcd_animation_page_t *page);
