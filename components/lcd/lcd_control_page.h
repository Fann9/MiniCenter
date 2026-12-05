/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "lvgl.h"

typedef enum {
    LCD_CONTROL_OVERVIEW,
    LCD_CONTROL_LIGHT,
    LCD_CONTROL_MOTOR,
    LCD_CONTROL_VIEW_COUNT,
} lcd_control_view_t;

enum { LCD_CONTROL_ITEM_LIGHT, LCD_CONTROL_ITEM_MOTOR };
enum { LCD_LIGHT_ITEM_OFF, LCD_LIGHT_ITEM_ON };
enum { LCD_MOTOR_ITEM_STOP, LCD_MOTOR_ITEM_FORWARD, LCD_MOTOR_ITEM_REVERSE };

typedef struct {
    lv_obj_t *options[3];
    lv_obj_t *status[2];
    lcd_control_view_t view;
    int selected;
} lcd_control_page_t;

lv_obj_t *lcd_control_page_create(lcd_control_page_t *page, lcd_control_view_t view);
int lcd_control_option_count(lcd_control_view_t view);
void lcd_control_page_update(lcd_control_page_t *page, int selected);
