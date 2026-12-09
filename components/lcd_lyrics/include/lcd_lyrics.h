/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>

void lcd_lyrics_task(void *arg);
void lcd_lyrics_set_environment(bool valid, int temperature, int humidity);
void lcd_lyrics_set_clock(unsigned minutes);
void lcd_lyrics_request_volume(void);
