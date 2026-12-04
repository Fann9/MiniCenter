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
    LCD_AUDIO_NONE,
    LCD_AUDIO_MUSIC,
    LCD_AUDIO_ANNOUNCEMENT,
} lcd_audio_request_t;

/* Run the dashboard and history pages in the calling task. Returns on display failure. */
void lcd_run_environment(lcd_read_environment_t read_environment);

/* Called by the button task. Returns the audio choice when confirmed in the playback page. */
lcd_audio_request_t lcd_request_navigation(lcd_navigation_action_t action);
void lcd_request_hold(bool forward, bool repeat);
