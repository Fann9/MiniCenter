/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_player_page.h"

#include <string.h>

#define BACKGROUND_COLOR 0x101114
#define TEXT_COLOR 0xF4F5F8
#define SUBTLE_COLOR 0x9A9CA4
#define PREVIOUS_COLOR 0x7F828A
#define TRACK_COLOR 0x303238
#define CONNECTED_COLOR 0x36E7A1
#define POPUP_COLOR 0x26282C
#define LYRIC_UPPER_Y 19
#define LYRIC_LOWER_Y 55
#define LYRIC_ROW_HEIGHT 26
#define LYRIC_WIDTH 294
#define LYRIC_TRANSITION_MS 320
#define LYRIC_TRANSITION_STEPS 1024
#define HEADING_SCROLL_PX_PER_SECOND 30
#define HEADING_SCROLL_PAUSE_MS 5000
#define METER_BOTTOM_Y 46
#define METER_MAX_HEIGHT 12
#define METER_HEIGHT_STEPS 16
#define METER_PLAYBACK_SLOWDOWN 3
#define POPUP_HOLD_MS 1400

enum { POPUP_NONE, POPUP_NOTICE, POPUP_VOLUME, POPUP_SEEK };

static const lv_anim_t horizontal_scroll = {
    .act_time = -400,
    .reverse_delay = 500,
    .repeat_delay = 500,
    .repeat_cnt = LV_ANIM_REPEAT_INFINITE,
};

static const lv_anim_t heading_scroll = {
    .act_time = -400,
    .repeat_delay = HEADING_SCROLL_PAUSE_MS,
    .repeat_cnt = LV_ANIM_REPEAT_INFINITE,
};

LV_FONT_DECLARE(lcd_lyrics_font);
LV_FONT_DECLARE(lcd_title_font);
LV_FONT_DECLARE(lcd_artist_font);

/* Single-color alpha masks drawn at the LCD's native pixel size. */
static const uint8_t thermometer_pixels[] = {
      0,   0,  64, 224,  64,   0,   0,
      0,   0,  96, 255,  96,   0,   0,
      0,   0,  96, 255,  96,   0,   0,
      0,   0,  96, 255,  96,   0,   0,
      0,   0,  96, 255,  96,   0,   0,
      0,   0,  96, 255,  96,   0,   0,
      0,   0, 160, 255, 160,   0,   0,
      0, 128, 255, 255, 255, 128,   0,
      0, 224, 255, 255, 255, 224,   0,
      0, 128, 255, 255, 255, 128,   0,
      0,   0, 128, 224, 128,   0,   0,
};

static const lv_image_dsc_t thermometer = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = 7, .h = 11, .stride = 7},
    .data_size = sizeof(thermometer_pixels),
    .data = thermometer_pixels,
};

static const uint8_t droplet_pixels[] = {
      0,   0,   0,  48, 224,  48,   0,   0,   0,
      0,   0,   0, 192,  96, 192,   0,   0,   0,
      0,   0, 112, 176,   0, 176, 112,   0,   0,
      0,  32, 224,  16,   0,  16, 224,  32,   0,
      0, 144, 144,   0,   0,   0, 144, 144,   0,
     32, 224,  32,   0,   0,   0,  32, 224,  32,
     64, 208,   0,   0,   0,   0,   0, 208,  64,
     16, 224,  64,   0,   0,   0,  64, 224,  16,
      0,  80, 224,  96,  32,  96, 224,  80,   0,
      0,   0,  64, 208, 255, 208,  64,   0,   0,
};

static const lv_image_dsc_t droplet = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = 9, .h = 10, .stride = 9},
    .data_size = sizeof(droplet_pixels),
    .data = droplet_pixels,
};

static const uint8_t music_note_pixels[] = {
      0,   0,   0,   0,   0, 192, 128,   0,   0,   0,
      0,   0,   0,   0,   0, 255, 255, 144,   0,   0,
      0,   0,   0,   0,   0, 255, 128, 192, 176,  16,
      0,   0,   0,   0,   0, 255,  64,   0, 128, 128,
      0,   0,   0,   0,   0, 255,  64,   0,   0,   0,
      0,   0,   0,   0,   0, 255,  64,   0,   0,   0,
      0,   0,  32, 128, 208, 255,  64,   0,   0,   0,
      0,  96, 240, 255, 255, 255,  32,   0,   0,   0,
     32, 240, 255, 255, 255, 160,   0,   0,   0,   0,
     16, 176, 255, 255, 128,   0,   0,   0,   0,   0,
      0,  32, 128,  96,   0,   0,   0,   0,   0,   0,
};

static const lv_image_dsc_t music_note = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = 10, .h = 11, .stride = 10},
    .data_size = sizeof(music_note_pixels),
    .data = music_note_pixels,
};

static const uint8_t bluetooth_pixels[] = {
      0,   0,   0,  48, 163,  20,   0,   0,   0,
      0,   0,   0,  96, 255, 215,  36,   0,   0,
      0,   0,   0,  96, 255, 231, 231,  56,   0,
    108, 227,  48,  96, 255,  28, 223, 243,  36,
     32, 215, 243, 167, 255, 116, 251, 191,   8,
      0,  16, 191, 255, 255, 255, 159,   4,   0,
      0,   0,  16, 239, 255, 207,   4,   0,   0,
      0,  28, 211, 255, 255, 255, 179,  12,   0,
     44, 231, 231, 155, 255,  88, 247, 207,  16,
     96, 199,  36,  96, 255,  44, 231, 231,  32,
      0,   0,   0,  96, 255, 243, 215,  40,   0,
      0,   0,   0,  96, 255, 195,  24,   0,   0,
      0,   0,   0,  40, 135,  12,   0,   0,   0,
};

static const lv_image_dsc_t bluetooth = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = 9, .h = 13, .stride = 9},
    .data_size = sizeof(bluetooth_pixels),
    .data = bluetooth_pixels,
};

static lv_obj_t *make_icon(lv_obj_t *parent, const lv_image_dsc_t *source, uint32_t color, int x, int y)
{
    lv_obj_t *icon = lv_image_create(parent);
    lv_image_set_src(icon, source);
    lv_obj_set_style_image_recolor(icon, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_pos(icon, x, y);
    return icon;
}

static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text_static(label, "");
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
    return label;
}

static bool set_label(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) == 0) {
        return false;
    }
    lv_label_set_text(label, text);
    return true;
}

static lv_obj_t *make_bar(lv_obj_t *parent, int width)
{
    lv_obj_t *bar = lv_bar_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, width, 3);
    lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, lv_color_hex(TRACK_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar, lv_color_hex(TEXT_COLOR), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_bar_set_range(bar, 0, 1000);
    return bar;
}

static void move_y(void *object, int32_t y)
{
    lv_obj_set_y(object, y);
}

static void text_opacity(void *object, int32_t opacity)
{
    if (lv_obj_get_style_text_opa(object, LV_PART_MAIN) != (lv_opa_t)opacity) {
        lv_obj_set_style_text_opa(object, (lv_opa_t)opacity, LV_PART_MAIN);
    }
}

static void animate(void *object, lv_anim_exec_xcb_t apply, int from, int to, uint32_t duration,
                    lv_anim_path_cb_t path, lv_anim_completed_cb_t completed)
{
    lv_anim_delete(object, apply);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, object);
    lv_anim_set_exec_cb(&animation, apply);
    lv_anim_set_values(&animation, from, to);
    lv_anim_set_duration(&animation, duration);
    lv_anim_set_path_cb(&animation, path);
    lv_anim_set_completed_cb(&animation, completed);
    lv_anim_start(&animation);
}

static void popup_opacity(void *context, int32_t opacity)
{
    lcd_player_page_t *page = context;
    page->popup_opacity = opacity;
    lv_obj_set_style_bg_opa(page->popup, opacity * LV_OPA_70 / LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_opa(page->popup, opacity * LV_OPA_60 / LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_text_opa(page->popup_label, opacity, LV_PART_MAIN);
    lv_obj_set_style_text_opa(page->popup_icon, opacity, LV_PART_MAIN);
    lv_obj_set_style_image_opa(page->popup_music_icon, opacity, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(page->popup_bar, opacity * LV_OPA_60 / LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(page->popup_bar, opacity, LV_PART_INDICATOR);
}

static void hide_popup(lv_anim_t *animation)
{
    lcd_player_page_t *page = animation->var;
    lv_obj_add_flag(page->popup, LV_OBJ_FLAG_HIDDEN);
}

static void dismiss_popup(lv_timer_t *timer)
{
    lcd_player_page_t *page = lv_timer_get_user_data(timer);
    const int y = lv_obj_get_y(page->popup);
    animate(page->popup, move_y, y, y + (page->popup_kind == POPUP_NOTICE ? -5 : 5),
            150, lv_anim_path_ease_in, NULL);
    animate(page, popup_opacity, page->popup_opacity, 0, 155, lv_anim_path_ease_in_out, hide_popup);
    page->popup_kind = POPUP_NONE;
    lv_timer_pause(timer);
}

static void show_popup(lcd_player_page_t *page, unsigned kind, const char *text, int progress)
{
    const bool notice = kind == POPUP_NOTICE;
    const bool volume = kind == POPUP_VOLUME;
    const bool new_kind = page->popup_kind != kind;
    const lv_font_t *font = notice ? &lcd_artist_font : LV_FONT_DEFAULT;
    lv_point_t text_size;
    lv_text_get_size(&text_size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    const int width = notice ? LV_CLAMP(72, text_size.x + 30, 134) : volume ? 144 : 166;
    const int y = notice ? 8 : volume ? 110 : 65;
    lv_obj_set_size(page->popup, width, notice ? 22 : volume ? 29 : 40);
    lv_obj_set_x(page->popup, (320 - width) / 2);
    lv_obj_set_style_text_font(page->popup_label, font, LV_PART_MAIN);
    lv_obj_set_style_text_align(page->popup_label, volume ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_size(page->popup_label, notice ? width - 27 : volume ? 29 : width - 16, notice ? 16 : 18);
    lv_obj_set_pos(page->popup_label, notice ? 20 : volume ? 105 : 8, notice ? 2 : volume ? 7 : 4);
    const bool text_changed = set_label(page->popup_label, text);
    lv_obj_set_flag(page->popup_music_icon, LV_OBJ_FLAG_HIDDEN, !notice);
    lv_obj_set_flag(page->popup_icon, LV_OBJ_FLAG_HIDDEN, !volume);
    if (notice) {
        lv_obj_add_flag(page->popup_bar, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(page->popup_bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(page->popup_bar, volume ? 63 : 136);
        lv_obj_set_pos(page->popup_bar, volume ? 35 : 14, volume ? 13 : 30);
        lv_bar_set_value(page->popup_bar, progress, LV_ANIM_OFF);
    }
    if (new_kind || (notice && text_changed)) {
        popup_opacity(page, 0);
        lv_obj_remove_flag(page->popup, LV_OBJ_FLAG_HIDDEN);
        animate(page->popup, move_y, y + (notice ? -10 : 10), y, 245, lv_anim_path_overshoot, NULL);
        animate(page, popup_opacity, 0, LV_OPA_COVER, 190, lv_anim_path_ease_out, NULL);
        page->popup_kind = kind;
    }
    lv_timer_reset(page->popup_timer);
    lv_timer_resume(page->popup_timer);
}

void lcd_player_show_volume(lcd_player_page_t *page, int volume)
{
    char label[8];
    lv_snprintf(label, sizeof(label), "%d", volume);
    show_popup(page, POPUP_VOLUME, label, volume * 10);
}

static void format_position(char *buffer, size_t size, bool known, uint32_t milliseconds)
{
    if (!known) {
        lv_snprintf(buffer, size, "--:--");
        return;
    }
    const unsigned seconds = milliseconds / 1000;
    lv_snprintf(buffer, size, "%u:%02u", seconds / 60, seconds % 60);
}

static void draw_meter(lv_event_t *event)
{
    lv_obj_t *bar = lv_event_get_current_target_obj(event);
    const int32_t height = *(const int32_t *)lv_obj_get_user_data(bar);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(bar, &area);
    area.y1 = area.y2 + 1 - height / METER_HEIGHT_STEPS;

    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = lv_obj_get_style_bg_color(bar, LV_PART_MAIN);
    lv_draw_rect(layer, &rect, &area);

    const int32_t fraction = height % METER_HEIGHT_STEPS;
    if (fraction) {
        // Blend the leading pixel row so height changes are visible between whole pixels.
        --area.y1;
        area.y2 = area.y1;
        rect.bg_opa = fraction * LV_OPA_COVER / METER_HEIGHT_STEPS;
        lv_draw_rect(layer, &rect, &area);
    }
}

static void meter_height(void *object, int32_t height)
{
    lv_obj_t *bar = object;
    int32_t *current = lv_obj_get_user_data(bar);
    if (*current != height) {
        *current = height;
        lv_obj_invalidate(bar);
    }
}

static void update_meter(lcd_player_page_t *page, bool connected, bool playing)
{
    playing = connected && playing;
    if (connected == page->meter_connected && playing == page->meter_playing) {
        return;
    }
    page->meter_connected = connected;
    page->meter_playing = playing;

    static const int peaks[] = {7, 12, 9};
    static const uint32_t periods[] = {510, 630, 550};
    for (unsigned i = 0; i < 3; ++i) {
        lv_obj_t *bar = page->meter[i];
        lv_anim_delete(bar, meter_height);
        if (!connected) {
            lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(bar, lv_color_hex(playing ? TEXT_COLOR : PREVIOUS_COLOR), LV_PART_MAIN);
        if (!playing) {
            animate(bar, meter_height, page->meter_height[i], 2 * METER_HEIGHT_STEPS, 160,
                    lv_anim_path_ease_out, NULL);
            continue;
        }

        lv_anim_t pulse;
        lv_anim_init(&pulse);
        lv_anim_set_var(&pulse, bar);
        lv_anim_set_exec_cb(&pulse, meter_height);
        lv_anim_set_values(&pulse, 3 * METER_HEIGHT_STEPS, peaks[i] * METER_HEIGHT_STEPS);
        lv_anim_set_delay(&pulse, i * 160 * METER_PLAYBACK_SLOWDOWN);
        lv_anim_set_duration(&pulse, periods[i] * METER_PLAYBACK_SLOWDOWN);
        lv_anim_set_reverse_duration(&pulse, periods[i] * METER_PLAYBACK_SLOWDOWN);
        lv_anim_set_repeat_count(&pulse, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&pulse, lv_anim_path_ease_in_out);
        lv_anim_start(&pulse);
    }
}

static void copy_one_line(char *output, size_t capacity, const char *text)
{
    const size_t length = strnlen(text, capacity - 1);
    for (size_t i = 0; i < length; ++i) {
        output[i] = text[i] == '\n' || text[i] == '\r' ? ' ' : text[i];
    }
    output[length] = '\0';
}

static void set_heading_text(lv_obj_t *label, const char *text, int width, int text_width)
{
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(label, width);
    lv_label_set_text(label, text);
    if (text_width > width) {
        const lv_font_t *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
        const int gap = lv_font_get_glyph_width(font, ' ', ' ') * LV_LABEL_WAIT_CHAR_COUNT;
        const uint32_t duration = lv_anim_speed_to_time(HEADING_SCROLL_PX_PER_SECOND, 0, text_width + gap);
        lv_obj_set_style_anim_duration(label, duration, LV_PART_MAIN);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    }
}

static void set_track_heading(lcd_player_page_t *page, const char *title, const char *artist)
{
    if (strcmp(page->heading, title) == 0 && strcmp(page->artist_text, artist) == 0) {
        return;
    }
    strcpy(page->heading, title);
    strcpy(page->artist_text, artist);
    char title_line[BT_SPEAKER_TRACK_BYTES];
    copy_one_line(title_line, sizeof(title_line), title);
    lv_point_t size;
    lv_text_get_size(&size, title_line, &lcd_title_font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    const int width = LV_CLAMP(1, size.x, artist[0] ? 165 : 251);
    set_heading_text(page->track, title_line, width, size.x);

    char artist_line[BT_SPEAKER_TRACK_BYTES];
    copy_one_line(artist_line, sizeof(artist_line), artist);
    lv_text_get_size(&size, artist_line, &lcd_artist_font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    lv_obj_set_pos(page->artist, 30 + width + 7, 34);
    set_heading_text(page->artist, artist_line, LV_MAX(1, 244 - width), size.x);
}

static int32_t interpolate_lyric(int32_t from, int32_t to, int32_t progress)
{
    const int32_t delta = (to - from) * progress;
    const int32_t half = LYRIC_TRANSITION_STEPS / 2;
    return from + (delta + (delta < 0 ? -half : half)) / LYRIC_TRANSITION_STEPS;
}

static int32_t lyric_path(const lv_anim_t *animation)
{
    // Limit the peak speed in the middle of the 36 px move.
    return (3 * lv_anim_path_linear(animation) + lv_anim_path_ease_in_out(animation)) / 4;
}

// The viewport only covers the ink. Keep animation coordinates relative to the full line.
static void set_row_y(lcd_player_page_t *page, unsigned index, int y)
{
    lv_obj_set_y(page->lyric_viewports[index], y - lv_obj_get_style_y(page->lyric_lines[index], LV_PART_MAIN));
}

static int row_y(lcd_player_page_t *page, unsigned index)
{
    return lv_obj_get_style_y(page->lyric_viewports[index], LV_PART_MAIN) +
           lv_obj_get_style_y(page->lyric_lines[index], LV_PART_MAIN);
}

static void lyric_transition(void *context, int32_t progress)
{
    lcd_player_page_t *page = context;
    lv_obj_t *outgoing = page->lyric_lines[(page->active_lyric + 2) % 3];
    lv_obj_t *current = page->lyric_lines[page->active_lyric];
    lv_obj_t *next = page->lyric_lines[(page->active_lyric + 1) % 3];
    const int outgoing_end = LYRIC_UPPER_Y - (LYRIC_LOWER_Y - LYRIC_UPPER_Y);
    set_row_y(page, (page->active_lyric + 2) % 3,
              interpolate_lyric(page->lyric_out_start_y, outgoing_end, progress));
    text_opacity(outgoing, interpolate_lyric(page->lyric_out_start_opacity, LV_OPA_TRANSP, progress));
    set_row_y(page, page->active_lyric, interpolate_lyric(page->lyric_in_start_y, LYRIC_UPPER_Y, progress));
    text_opacity(current, interpolate_lyric(page->lyric_in_start_opacity, LV_OPA_COVER, progress));
    if (page->next_lyric[0]) {
        set_row_y(page, (page->active_lyric + 1) % 3,
                  interpolate_lyric(LYRIC_LOWER_Y + 6, LYRIC_LOWER_Y, progress));
        text_opacity(next, interpolate_lyric(LV_OPA_TRANSP, LV_OPA_COVER, progress));
    }
    if (progress == LYRIC_TRANSITION_STEPS) {
        lv_obj_add_flag(page->lyric_viewports[(page->active_lyric + 2) % 3], LV_OBJ_FLAG_HIDDEN);
        lv_anim_delete(outgoing, NULL);
        lv_label_set_long_mode(current, LV_LABEL_LONG_MODE_SCROLL);
        if (page->next_lyric[0]) {
            lv_label_set_long_mode(next, LV_LABEL_LONG_MODE_SCROLL);
        }
    }
}

typedef struct {
    const lv_font_t *font;
    int top;
    int bottom;
} lyric_bounds_t;

// Collect vertical bounds during LVGL's width measurement, once per new line.
static bool measure_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *glyph, uint32_t letter, uint32_t next)
{
    lyric_bounds_t *bounds = font->user_data;
    if (!bounds->font->get_glyph_dsc(bounds->font, glyph, letter, next)) {
        // Keep the entire row for missing glyph placeholders.
        bounds->top = 0;
        bounds->bottom = LYRIC_ROW_HEIGHT;
        return false;
    }
    if (glyph->box_h) {
        const int bottom = font->line_height - font->base_line - glyph->ofs_y;
        bounds->top = LV_MIN(bounds->top, bottom - glyph->box_h);
        bounds->bottom = LV_MAX(bounds->bottom, bottom);
    }
    return true;
}

static void set_lyric_row(lcd_player_page_t *page, unsigned index, const char *text, bool active)
{
    lv_obj_t *viewport = page->lyric_viewports[index];
    lv_obj_t *line = page->lyric_lines[index];
    if (!text[0]) {
        lv_obj_add_flag(viewport, LV_OBJ_FLAG_HIDDEN);
        lv_anim_delete(line, NULL);
        return;
    }
    const lv_font_t *font = active ? &lcd_lyrics_font : &lcd_title_font;
    char single_line[BT_SPEAKER_TEXT_BYTES];
    copy_one_line(single_line, sizeof(single_line), text);
    lv_point_t size;
    lyric_bounds_t bounds = {.font = font, .top = LYRIC_ROW_HEIGHT};
    lv_font_t measure = *font;
    measure.get_glyph_dsc = measure_glyph;
    measure.user_data = &bounds;
    lv_text_get_size(&size, single_line, &measure, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    const int top = LV_CLAMP(0, bounds.top, LYRIC_ROW_HEIGHT - 1);
    const int bottom = LV_CLAMP(top + 1, bounds.bottom, LYRIC_ROW_HEIGHT);

    // Move the clipping viewport vertically without restarting the label's horizontal scroll.
    const int width = LV_CLAMP(2, size.x, LYRIC_WIDTH);
    lv_label_set_long_mode(line, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_size(viewport, width, bottom - top);
    lv_obj_set_x(viewport, (LYRIC_WIDTH - width) / 2);
    lv_obj_set_y(line, -top);
    lv_obj_set_width(line, width);
    lv_obj_set_style_text_font(line, font, LV_PART_MAIN);
    // The viewport is already centered. Avoid measuring the line again on every DMA strip.
    lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_style_text_color(line, lv_color_hex(active ? TEXT_COLOR : PREVIOUS_COLOR), LV_PART_MAIN);
    lv_label_set_text(line, single_line);
    lv_obj_remove_flag(viewport, LV_OBJ_FLAG_HIDDEN);
}

static void set_next_lyric(lcd_player_page_t *page, const char *next)
{
    strcpy(page->next_lyric, next);
    set_lyric_row(page, (page->active_lyric + 1) % 3, next, false);
}

static void set_lyrics(lcd_player_page_t *page, const char *lyric, const char *next, bool has_lyric)
{
    if (page->has_lyric == has_lyric && !strcmp(page->lyric, lyric)) {
        if (strcmp(page->next_lyric, next) != 0) {
            set_next_lyric(page, next);
            if (next[0] && !lv_anim_get(page, lyric_transition)) {
                const unsigned upcoming = (page->active_lyric + 1) % 3;
                lv_obj_t *line = page->lyric_lines[upcoming];
                set_row_y(page, upcoming, LYRIC_LOWER_Y);
                text_opacity(line, LV_OPA_COVER);
                lv_label_set_long_mode(line, LV_LABEL_LONG_MODE_SCROLL);
            }
        }
        return;
    }

    const bool promote = has_lyric && page->has_lyric;
    lv_anim_delete(page, lyric_transition);
    if (!promote) {
        page->active_lyric = 0;
        for (unsigned i = 0; i < 3; ++i) {
            lv_obj_add_flag(page->lyric_viewports[i], LV_OBJ_FLAG_HIDDEN);
            lv_anim_delete(page->lyric_lines[i], NULL);
        }
    } else {
        lv_obj_t *outgoing = page->lyric_lines[page->active_lyric];
        lv_anim_t *scroll = lv_anim_get(outgoing, NULL);
        if (scroll) {
            lv_anim_pause(scroll);
        }
        lv_obj_set_style_text_color(outgoing, lv_color_hex(PREVIOUS_COLOR), LV_PART_MAIN);
        page->lyric_out_start_y = row_y(page, page->active_lyric);
        page->lyric_out_start_opacity = lv_obj_get_style_text_opa(outgoing, LV_PART_MAIN);
        page->active_lyric = (page->active_lyric + 1) % 3;
    }

    lv_obj_t *current = page->lyric_lines[page->active_lyric];
    const bool had_next = promote && !strcmp(page->next_lyric, lyric);
    page->lyric_in_start_y = had_next ? row_y(page, page->active_lyric) : LYRIC_LOWER_Y;
    page->lyric_in_start_opacity = had_next ?
        LV_MIN(LV_OPA_80, lv_obj_get_style_text_opa(current, LV_PART_MAIN)) : LV_OPA_20;
    strcpy(page->lyric, lyric);
    page->has_lyric = has_lyric;
    set_lyric_row(page, page->active_lyric, lyric, true);
    set_next_lyric(page, next);
    if (promote) {
        animate(page, lyric_transition, 0, LYRIC_TRANSITION_STEPS, LYRIC_TRANSITION_MS,
                lyric_path, NULL);
    } else {
        set_row_y(page, page->active_lyric, LYRIC_UPPER_Y);
        text_opacity(current, LV_OPA_COVER);
        lv_label_set_long_mode(current, LV_LABEL_LONG_MODE_SCROLL);
        const unsigned upcoming = (page->active_lyric + 1) % 3;
        lv_obj_t *line = page->lyric_lines[upcoming];
        if (next[0]) {
            set_row_y(page, upcoming, LYRIC_LOWER_Y);
            text_opacity(line, LV_OPA_COVER);
            lv_label_set_long_mode(line, LV_LABEL_LONG_MODE_SCROLL);
        }
    }
}

void lcd_player_set_top_row(const lcd_player_page_t *page, int minutes, bool sensor_valid,
                            int temperature, int humidity)
{
    char text[32];
    if (minutes < 0) {
        set_label(page->clock, "--:--");
    } else {
        lv_snprintf(text, sizeof(text), "%02d:%02d", minutes / 60, minutes % 60);
        set_label(page->clock, text);
    }
    if (sensor_valid) {
        lv_snprintf(text, sizeof(text), "%d°", temperature);
        set_label(page->temperature, text);
        lv_snprintf(text, sizeof(text), "%d%%", humidity);
        set_label(page->humidity, text);
    } else {
        set_label(page->temperature, "--°");
        set_label(page->humidity, "--%");
    }
}

void lcd_player_set_playback(lcd_player_page_t *page, const bt_speaker_playback_t *playback,
                             const char *current_lyric, const char *next_lyric)
{
    const bool changed_track = page->track_generation != playback->track_generation;
    page->track_generation = playback->track_generation;
    lv_obj_set_flag(page->bluetooth, LV_OBJ_FLAG_HIDDEN, !playback->connected);
    update_meter(page, playback->connected, playback->playing);
    if (!playback->connected) {
        page->notified_track = 0;
        set_track_heading(page, "MiniCenter Speaker", "");
        set_lyrics(page, "等待蓝牙连接", "", false);
    } else {
        const char *title = playback->title;
        const char *artist = playback->artist;
        const bool new_track_info = page->notified_track != playback->track_generation;
        if (title[0] && artist[0] && new_track_info && page->notified_track &&
                (strcmp(page->heading, title) || strcmp(page->artist_text, artist))) {
            char notice[2 * BT_SPEAKER_TRACK_BYTES + 8];
            lv_snprintf(notice, sizeof(notice), "%s — %s", title, artist);
            show_popup(page, POPUP_NOTICE, notice, 0);
        }
        if (title[0]) {
            set_track_heading(page, title, artist);
            if (artist[0] || !page->notified_track) {
                page->notified_track = playback->track_generation;
            }
        } else if (artist[0]) {
            set_track_heading(page, "--", artist);
        }
        if (current_lyric[0]) {
            set_lyrics(page, current_lyric, next_lyric, true);
        } else if (!page->has_lyric) {
            set_lyrics(page, "", next_lyric, false);
        }
    }

    char position[16], duration[16], timing[36];
    format_position(position, sizeof(position), playback->connected && playback->position_known, playback->position_ms);
    format_position(duration, sizeof(duration), playback->connected && playback->duration_ms, playback->duration_ms);
    lv_snprintf(timing, sizeof(timing), "%s / %s", position, duration);
    set_label(page->timing, timing);
    const int progress = playback->connected && playback->position_known && playback->duration_ms ?
                         (int)((uint64_t)playback->position_ms * 1000 / playback->duration_ms) : 0;
    if (lv_bar_get_value(page->progress) != progress) {
        lv_bar_set_value(page->progress, progress, LV_ANIM_OFF);
    }
    if (page->seek_generation != playback->seek_generation) {
        if (playback->connected && playback->position_known && !changed_track) {
            show_popup(page, POPUP_SEEK, timing, progress);
        }
        page->seek_generation = playback->seek_generation;
    }
}

void lcd_player_page_init(lcd_player_page_t *page, lv_obj_t *screen)
{
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(BACKGROUND_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);

    page->clock = make_label(screen, LV_FONT_DEFAULT, TEXT_COLOR);
    lv_obj_set_pos(page->clock, 13, 10);
    make_icon(screen, &thermometer, SUBTLE_COLOR, 229, 12);
    page->temperature = make_label(screen, LV_FONT_DEFAULT, SUBTLE_COLOR);
    lv_obj_set_pos(page->temperature, 241, 10);
    make_icon(screen, &droplet, SUBTLE_COLOR, 272, 12);
    page->humidity = make_label(screen, LV_FONT_DEFAULT, SUBTLE_COLOR);
    lv_obj_set_pos(page->humidity, 284, 10);
    page->bluetooth = make_icon(screen, &bluetooth, CONNECTED_COLOR, 14, 35);
    page->track = make_label(screen, &lcd_title_font, TEXT_COLOR);
    lv_obj_set_size(page->track, 251, 21);
    lv_obj_set_style_anim(page->track, &heading_scroll, LV_PART_MAIN);
    lv_obj_set_pos(page->track, 30, 30);
    page->artist = make_label(screen, &lcd_artist_font, SUBTLE_COLOR);
    lv_obj_set_height(page->artist, 16);
    lv_obj_set_style_anim(page->artist, &heading_scroll, LV_PART_MAIN);

    for (unsigned i = 0; i < 3; ++i) {
        lv_obj_t *bar = lv_obj_create(screen);
        page->meter[i] = bar;
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 2, METER_MAX_HEIGHT);
        lv_obj_set_pos(bar, 293 + (int)i * 5, METER_BOTTOM_Y - METER_MAX_HEIGHT);
        page->meter_height[i] = 2 * METER_HEIGHT_STEPS;
        lv_obj_set_user_data(bar, &page->meter_height[i]);
        lv_obj_add_event_cb(bar, draw_meter, LV_EVENT_DRAW_MAIN, NULL);
        lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_t *lyric_view = lv_obj_create(screen);
    lv_obj_remove_style_all(lyric_view);
    lv_obj_remove_flag(lyric_view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(lyric_view, 13, 51);
    lv_obj_set_size(lyric_view, LYRIC_WIDTH, 90);
    for (unsigned i = 0; i < 3; ++i) {
        lv_obj_t *viewport = lv_obj_create(lyric_view);
        lv_obj_remove_style_all(viewport);
        lv_obj_remove_flag(viewport, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(viewport, LYRIC_WIDTH, LYRIC_ROW_HEIGHT);
        lv_obj_set_pos(viewport, 0, LYRIC_UPPER_Y);
        page->lyric_viewports[i] = viewport;
        lv_obj_t *line = make_label(viewport, &lcd_lyrics_font, TEXT_COLOR);
        page->lyric_lines[i] = line;
        lv_obj_set_size(line, LYRIC_WIDTH, LYRIC_ROW_HEIGHT);
        lv_obj_set_style_anim(line, &horizontal_scroll, LV_PART_MAIN);
        lv_obj_set_style_anim_duration(line, lv_anim_speed_clamped(72, 300, 6500), LV_PART_MAIN);
    }

    page->progress = make_bar(screen, 294);
    lv_obj_set_pos(page->progress, 13, 142);
    page->timing = make_label(screen, LV_FONT_DEFAULT, SUBTLE_COLOR);
    lv_obj_align(page->timing, LV_ALIGN_TOP_RIGHT, -13, 150);

    page->popup = lv_obj_create(screen);
    lv_obj_remove_style_all(page->popup);
    lv_obj_remove_flag(page->popup, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(page->popup, 8, LV_PART_MAIN);
    lv_obj_set_style_bg_color(page->popup, lv_color_hex(POPUP_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(page->popup, LV_OPA_70, LV_PART_MAIN);
    lv_obj_set_style_border_width(page->popup, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(page->popup, lv_color_hex(0x41434A), LV_PART_MAIN);
    page->popup_icon = make_label(page->popup, LV_FONT_DEFAULT, TEXT_COLOR);
    lv_label_set_text_static(page->popup_icon, LV_SYMBOL_VOLUME_MID);
    lv_obj_set_pos(page->popup_icon, 12, 7);
    page->popup_music_icon = make_icon(page->popup, &music_note, TEXT_COLOR, 8, 5);
    page->popup_label = make_label(page->popup, &lcd_title_font, TEXT_COLOR);
    lv_label_set_long_mode(page->popup_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(page->popup_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    page->popup_bar = make_bar(page->popup, 140);
    lv_obj_add_flag(page->popup, LV_OBJ_FLAG_HIDDEN);
    page->popup_timer = lv_timer_create(dismiss_popup, POPUP_HOLD_MS, page);
    lv_timer_pause(page->popup_timer);

    lcd_player_set_top_row(page, -1, false, 0, 0);
    lcd_player_set_playback(page, &(bt_speaker_playback_t){0}, "", "");
}

void lcd_player_page_deinit(lcd_player_page_t *page)
{
    lv_anim_delete(page, lyric_transition);
    lv_anim_delete(page, popup_opacity);
    if (page->popup_timer) {
        lv_timer_delete(page->popup_timer);
    }
}
