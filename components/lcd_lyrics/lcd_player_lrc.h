/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stddef.h>

#include "bt_speaker.h"

typedef struct lcd_lrc_entry lcd_lrc_entry_t;

typedef struct {
    lcd_lrc_entry_t *entries;
    size_t count;
    size_t cached_next;
    char title[BT_SPEAKER_TRACK_BYTES];
    char artist[BT_SPEAKER_TRACK_BYTES];
    char current[BT_SPEAKER_TEXT_BYTES];
    char next[BT_SPEAKER_TEXT_BYTES];
} lcd_lrc_t;

void lcd_lrc_load(lcd_lrc_t *lrc, const char *path);
bool lcd_lrc_get_lines(lcd_lrc_t *lrc, const char *path, const bt_speaker_playback_t *playback,
                       const char **current, const char **next);
void lcd_lrc_release(lcd_lrc_t *lrc);
