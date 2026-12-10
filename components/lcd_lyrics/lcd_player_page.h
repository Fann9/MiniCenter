/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "bt_speaker.h"
#include "lvgl.h"

typedef struct {
    lv_obj_t *clock;
    lv_obj_t *temperature;
    lv_obj_t *humidity;
    lv_obj_t *bluetooth;
    lv_obj_t *track;
    lv_obj_t *artist;
    lv_obj_t *meter[3];
    int32_t meter_height[3];
    lv_obj_t *lyric_viewports[3];
    lv_obj_t *lyric_lines[3];
    lv_obj_t *progress;
    lv_obj_t *timing;
    lv_obj_t *popup;
    lv_obj_t *popup_icon;
    lv_obj_t *popup_music_icon;
    lv_obj_t *popup_label;
    lv_obj_t *popup_bar;
    lv_timer_t *popup_timer;
    bool has_lyric;
    bool meter_connected;
    bool meter_playing;
    unsigned active_lyric;
    int32_t lyric_out_start_y;
    int32_t lyric_in_start_y;
    lv_opa_t lyric_out_start_opacity;
    lv_opa_t lyric_in_start_opacity;
    unsigned popup_kind;
    int32_t popup_opacity;
    uint32_t track_generation;
    uint32_t notified_track;
    uint32_t seek_generation;
    char heading[BT_SPEAKER_TRACK_BYTES];
    char artist_text[BT_SPEAKER_TRACK_BYTES];
    char lyric[BT_SPEAKER_TEXT_BYTES];
    char next_lyric[BT_SPEAKER_TEXT_BYTES];
} lcd_player_page_t;

void lcd_player_page_init(lcd_player_page_t *page, lv_obj_t *screen);
void lcd_player_set_top_row(const lcd_player_page_t *page, int minutes, bool sensor_valid,
                            int temperature, int humidity);
void lcd_player_set_playback(lcd_player_page_t *page, const bt_speaker_playback_t *playback,
                             const char *current_lyric, const char *next_lyric);
void lcd_player_show_volume(lcd_player_page_t *page, int volume);
void lcd_player_page_deinit(lcd_player_page_t *page);
