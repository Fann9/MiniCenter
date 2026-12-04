/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_weather_page.h"

#include <stdio.h>
#include <string.h>

#define LCD_WEATHER_WIDTH 320
#define LCD_WEATHER_HEIGHT 170
#define CONDITION_X 12
#define CONDITION_Y 50
#define CONDITION_WIDTH 112
#define CONDITION_HEIGHT 36
#define CONDITION_BYTES (CONDITION_WIDTH * CONDITION_HEIGHT * 2)
#define FORECAST_WIDTH 88
#define CURRENT_WIDTH 78
#define CURRENT_BASELINE_Y 139
#define UPDATE_INTERVAL_MS (30 * 60 * 1000)
#define RETRY_INTERVAL_MS (60 * 1000)
#define SYNC_RETRY_INTERVAL_MS 5000
#define SECONDS_PER_DAY 86400

extern const uint8_t weather_background_start[] asm("_binary_weather_background_rgb565_start");
extern const uint8_t weather_background_end[] asm("_binary_weather_background_rgb565_end");
extern const uint8_t weather_conditions_start[] asm("_binary_weather_conditions_rgb565_start");
extern const uint8_t weather_conditions_end[] asm("_binary_weather_conditions_rgb565_end");
LV_FONT_DECLARE(lcd_temperature_bold);
LV_FONT_DECLARE(lcd_temperature_compact);

#define RGB565_IMAGE(width, height, pixels) {                 \
    .header = {                                              \
        .magic = LV_IMAGE_HEADER_MAGIC,                       \
        .cf = LV_COLOR_FORMAT_RGB565,                         \
        .w = (width), .h = (height), .stride = (width) * 2,     \
    },                                                       \
    .data_size = (width) * (height) * 2, .data = (pixels),      \
}

static const lv_image_dsc_t background =
    RGB565_IMAGE(LCD_WEATHER_WIDTH, LCD_WEATHER_HEIGHT, weather_background_start);
static const lv_image_dsc_t conditions[] = {
    RGB565_IMAGE(CONDITION_WIDTH, CONDITION_HEIGHT, weather_conditions_start),
    RGB565_IMAGE(CONDITION_WIDTH, CONDITION_HEIGHT, weather_conditions_start + CONDITION_BYTES),
    RGB565_IMAGE(CONDITION_WIDTH, CONDITION_HEIGHT, weather_conditions_start + 2 * CONDITION_BYTES),
    RGB565_IMAGE(CONDITION_WIDTH, CONDITION_HEIGHT, weather_conditions_start + 3 * CONDITION_BYTES),
    RGB565_IMAGE(CONDITION_WIDTH, CONDITION_HEIGHT, weather_conditions_start + 4 * CONDITION_BYTES),
};

#if LV_FONT_MONTSERRAT_22
#define WEATHER_SMALL_FONT (&lv_font_montserrat_22)
#else
#define WEATHER_SMALL_FONT (&lv_font_montserrat_14)
#endif
static lv_obj_t *create_label(lv_obj_t *screen, int x, int y, int width, lv_text_align_t align)
{
    lv_obj_t *label = lv_label_create(screen);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_font(label, WEATHER_SMALL_FONT, 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    return label;
}

static void set_text(lv_obj_t *obj, const char *text)
{
    if (strcmp(lv_label_get_text(obj), text)) {
        lv_label_set_text(obj, text);
    }
}

static bool text_fits(const char *text, const lv_font_t *font, int width)
{
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    return size.x <= width;
}

static void set_temperature_font(lv_obj_t *label, const lv_font_t *font)
{
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_y(label, CURRENT_BASELINE_Y - font->line_height + font->base_line);
}

lv_obj_t *lcd_weather_page_create(lcd_weather_page_t *page)
{
    if ((uintptr_t)weather_background_end - (uintptr_t)weather_background_start != background.data_size ||
        (uintptr_t)weather_conditions_end - (uintptr_t)weather_conditions_start !=
        CONDITION_BYTES * (sizeof(conditions) / sizeof(conditions[0]))) {
        return NULL;
    }
    lv_obj_t *screen = lv_obj_create(NULL);
    if (!screen) {
        return NULL;
    }
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *image = lv_image_create(screen);
    lv_image_set_src(image, &background);

    page->clock = create_label(screen, 93, 13, 84, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(page->clock, "--:--");
    page->temperature = create_label(screen, 0, 0, CURRENT_WIDTH, LV_TEXT_ALIGN_RIGHT);
    set_temperature_font(page->temperature, &lcd_temperature_bold);
    lv_label_set_text(page->temperature, "--");
    page->condition = lv_image_create(screen);
    lv_obj_set_pos(page->condition, CONDITION_X, CONDITION_Y);
    lv_obj_add_flag(page->condition, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < WEATHER_DISPLAY_DAYS; ++i) {
        page->forecast[i] = create_label(screen, 225, 51 + 30 * i, FORECAST_WIDTH, LV_TEXT_ALIGN_RIGHT);
        lv_label_set_text(page->forecast[i], "--°/--°");
    }
    return screen;
}

static void update_current(lcd_weather_page_t *page, const weather_snapshot_t *weather)
{
    char text[8] = "--";
    if (weather->current_valid) {
        snprintf(text, sizeof(text), "%d", weather->current_c);
    }
    if (strcmp(lv_label_get_text(page->temperature), text)) {
        const lv_font_t *font = text_fits(text, &lcd_temperature_bold, CURRENT_WIDTH) ?
                               &lcd_temperature_bold : &lcd_temperature_compact;
        set_temperature_font(page->temperature, font);
        lv_label_set_text(page->temperature, text);
    }

    if (page->displayed_condition != weather->condition) {
        page->displayed_condition = weather->condition;
        if (weather->condition >= WEATHER_CONDITION_OVERCAST && weather->condition <= WEATHER_CONDITION_FOG) {
            lv_image_set_src(page->condition, &conditions[weather->condition - WEATHER_CONDITION_OVERCAST]);
            lv_obj_remove_flag(page->condition, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(page->condition, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static unsigned update_forecast(lcd_weather_page_t *page, const weather_snapshot_t *weather, time_t now)
{
    unsigned matched = 0;
    for (int i = 0; i < WEATHER_DISPLAY_DAYS; ++i) {
        char text[24] = "--°/--°";
        char date[11];
        struct tm local;
        const time_t day = now + i * SECONDS_PER_DAY;
        if (now && gmtime_r(&day, &local) && strftime(date, sizeof(date), "%Y-%m-%d", &local)) {
            for (int j = 0; j < WEATHER_DISPLAY_DAYS; ++j) {
                const weather_day_t *forecast = &weather->days[j];
                if (!strcmp(date, forecast->date)) {
                    snprintf(text, sizeof(text), "%d°/%d°", forecast->high_c, forecast->low_c);
                    ++matched;
                    break;
                }
            }
        }
        if (strcmp(lv_label_get_text(page->forecast[i]), text)) {
            const lv_font_t *font = text_fits(text, WEATHER_SMALL_FONT, FORECAST_WIDTH) ?
                                    WEATHER_SMALL_FONT : &lv_font_montserrat_14;
            lv_obj_set_style_text_font(page->forecast[i], font, 0);
            lv_label_set_text(page->forecast[i], text);
        }
    }
    return matched;
}

void lcd_weather_page_update(lcd_weather_page_t *page)
{
    const time_t now = weather_local_time();
    char clock[6] = "--:--";
    struct tm local;
    if (now && gmtime_r(&now, &local)) {
        strftime(clock, sizeof(clock), "%H:%M", &local);
    }
    set_text(page->clock, clock);

    const weather_snapshot_t weather = weather_read_snapshot();
    update_current(page, &weather);
    const unsigned forecast_days = update_forecast(page, &weather, now);
    const bool complete = weather.current_valid && forecast_days == WEATHER_DISPLAY_DAYS;
    uint32_t interval = now ? RETRY_INTERVAL_MS : SYNC_RETRY_INTERVAL_MS;
    if (complete) {
        interval = UPDATE_INTERVAL_MS;
    }
    if (!page->requested || lv_tick_elaps(page->last_attempt_ms) >= interval) {
        page->requested = true;
        page->last_attempt_ms = lv_tick_get();
        weather_refresh_display();
    }
}
