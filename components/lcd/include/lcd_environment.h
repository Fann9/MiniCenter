/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t sequence;
    double temperature_c;
    double humidity_pct;
    double illuminance_lx;
    bool aht20_valid;
    bool bh1750_valid;
} lcd_environment_t;

typedef lcd_environment_t (*lcd_read_environment_t)(void);

typedef enum {
    LCD_NAV_PREVIOUS,
    LCD_NAV_NEXT,
    LCD_NAV_CONFIRM,
    LCD_NAV_BACK,
} lcd_navigation_action_t;

typedef enum {
    LCD_COMMAND_NONE,
    LCD_COMMAND_PLAY_MUSIC,
    LCD_COMMAND_ANNOUNCE,
    LCD_COMMAND_LIGHT_OFF,
    LCD_COMMAND_LIGHT_ON,
    LCD_COMMAND_MOTOR_STOP,
    LCD_COMMAND_MOTOR_FORWARD,
    LCD_COMMAND_MOTOR_REVERSE,
} lcd_command_t;

/* Run the dashboard and history pages in the calling task. Returns on display failure. */
void lcd_run_environment(lcd_read_environment_t read_environment);

/* Called by the button task. Returns a command for the application to dispatch. */
lcd_command_t lcd_request_navigation(lcd_navigation_action_t action);
void lcd_request_hold(bool forward, bool repeat);
