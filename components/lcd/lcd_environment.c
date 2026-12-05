/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_environment.h"
#include "lcd_animation_page.h"
#include "lcd_control_page.h"
#include "lcd_playback_page.h"
#include "lcd_volume_page.h"
#include "lcd_weather_page.h"

#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_i80.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iis_voice.h"
#include "lvgl.h"

#define LCD_WIDTH 320
#define LCD_HEIGHT 170
#define STARTUP_LOGO_HEIGHT 86
#define LCD_X_OFFSET 0
#define LCD_Y_OFFSET 35
#define LCD_INVERT_COLORS true
#define LCD_STRIP_ROWS 8
#define LCD_STRIP_BYTES (LCD_WIDTH * LCD_STRIP_ROWS * 2)
#define LCD_WRITE_HZ 4000000
#define ENV_REFRESH_MS 200
#define WEATHER_PAGE_TICK_MS 250
#define VALUE_X 50
#define VALUE_WIDTH 55
#define HISTORY_INTERVAL_MS 1000
#define HISTORY_SECONDS 60
#define HISTORY_POINTS (HISTORY_SECONDS + 1)
#define PLOT_X 55
#define PLOT_Y 42
#define PLOT_WIDTH 247
#define PLOT_HEIGHT 100
#define PLOT_X_TICKS 5
#define PLOT_Y_TICKS 3

enum {
    TEMPERATURE,
    HUMIDITY,
    ILLUMINANCE,
    TREND_COUNT,
};

enum {
    SPLASH_PAGE,
    DASHBOARD_PAGE,
    WEATHER_PAGE,
    CONTROL_PAGE,
    ANIMATION_PAGE,
    FIRST_TREND_PAGE,
    VOLUME_PAGE = FIRST_TREND_PAGE + TREND_COUNT,
    PLAYBACK_PAGE,
    LIGHT_PAGE,
    MOTOR_PAGE,
    PAGE_COUNT,
};

static const char *const TAG = "lcd_environment";
static atomic_int requested_page = SPLASH_PAGE;
static atomic_int requested_audio_option = LCD_AUDIO_OPTION_MUSIC;
static atomic_int requested_control_option[LCD_CONTROL_VIEW_COUNT];
static atomic_bool controls_ready;
extern const uint8_t startup_logo_start[] asm("_binary_startup_logo_rgb565_start");
extern const uint8_t startup_logo_end[] asm("_binary_startup_logo_rgb565_end");
extern const uint8_t dashboard_start[] asm("_binary_dashboard_rgb565_start");
extern const uint8_t dashboard_end[] asm("_binary_dashboard_rgb565_end");

static const lv_image_dsc_t startup_logo = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .w = LCD_WIDTH,
        .h = STARTUP_LOGO_HEIGHT,
        .stride = LCD_WIDTH * 2,
    },
    .data_size = LCD_WIDTH * STARTUP_LOGO_HEIGHT * 2,
    .data = startup_logo_start,
};

static const lv_image_dsc_t background = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .w = LCD_WIDTH,
        .h = LCD_HEIGHT,
        .stride = LCD_WIDTH * 2,
    },
    .data_size = LCD_WIDTH * LCD_HEIGHT * 2,
    .data = dashboard_start,
};

typedef struct {
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_handle_t panel;
    esp_err_t status;
} lcd_transfer_t;

typedef struct {
    lcd_read_environment_t read;
    lv_obj_t *temperature;
    lv_obj_t *humidity;
    lv_obj_t *illuminance;
} dashboard_t;

typedef struct {
    const char *title;
    const char *unit;
    uint32_t color;
    int scale;
    int padding;
    int default_high;
} trend_style_t;

static const trend_style_t trend_styles[TREND_COUNT] = {
    [TEMPERATURE] = {"Temperature", "°C", 0xb1462f, 10, 10, 400},
    [HUMIDITY] = {"Humidity", "%", 0x126e97, 10, 20, 1000},
    [ILLUMINANCE] = {"Light", "lx", 0x97700b, 1, 10, 1000},
};

typedef struct {
    lv_obj_t *chart;
    lv_chart_series_t *series;
    lv_obj_t *reading;
    lv_obj_t *y_labels[PLOT_Y_TICKS];
} trend_t;

typedef struct {
    lcd_read_environment_t read;
    trend_t trends[TREND_COUNT];
    uint32_t last_tick;
    uint32_t last_sequence;
} history_t;

static lcd_control_view_t get_control_view(int page)
{
    switch (page) {
    case CONTROL_PAGE:
        return LCD_CONTROL_OVERVIEW;
    case LIGHT_PAGE:
        return LCD_CONTROL_LIGHT;
    case MOTOR_PAGE:
        return LCD_CONTROL_MOTOR;
    default:
        return LCD_CONTROL_VIEW_COUNT;
    }
}

static void move_control_option(lcd_control_view_t view, int step)
{
    const int count = lcd_control_option_count(view);
    const int option = atomic_load_explicit(&requested_control_option[view], memory_order_relaxed);
    atomic_store_explicit(&requested_control_option[view], (option + step + count) % count,
                          memory_order_relaxed);
}

lcd_command_t lcd_request_navigation(lcd_navigation_action_t action)
{
    const int page = atomic_load_explicit(&requested_page, memory_order_relaxed);
    if (page == SPLASH_PAGE) {
        atomic_store_explicit(&requested_page, WEATHER_PAGE, memory_order_relaxed);
        return LCD_COMMAND_NONE;
    }
    int target = page;
    lcd_command_t command = LCD_COMMAND_NONE;
    const bool in_audio_pages = page == VOLUME_PAGE || page == PLAYBACK_PAGE;
    const lcd_control_view_t view = get_control_view(page);
    switch (action) {
    case LCD_NAV_PREVIOUS:
    case LCD_NAV_NEXT: {
        if (in_audio_pages) {
            target = page == VOLUME_PAGE ? PLAYBACK_PAGE : VOLUME_PAGE;
            break;
        }
        const int step = action == LCD_NAV_NEXT ? 1 : -1;
        if (view == LCD_CONTROL_LIGHT || view == LCD_CONTROL_MOTOR) {
            move_control_option(view, step);
            break;
        }
        const bool in_trends = page >= FIRST_TREND_PAGE && page < VOLUME_PAGE;
        const int first = in_trends ? FIRST_TREND_PAGE : DASHBOARD_PAGE;
        const int count = in_trends ? TREND_COUNT : FIRST_TREND_PAGE - DASHBOARD_PAGE;
        target = first + (page - first + count + step) % count;
        break;
    }
    case LCD_NAV_CONFIRM:
        if (page == DASHBOARD_PAGE) {
            target = FIRST_TREND_PAGE;
        } else if (page == ANIMATION_PAGE) {
            target = VOLUME_PAGE;
        } else if (page == PLAYBACK_PAGE) {
            const int option = atomic_load_explicit(&requested_audio_option, memory_order_relaxed);
            return option % LCD_AUDIO_OPTION_COUNT == LCD_AUDIO_OPTION_MUSIC
                   ? LCD_COMMAND_PLAY_MUSIC : LCD_COMMAND_ANNOUNCE;
        } else if (view != LCD_CONTROL_VIEW_COUNT && atomic_load(&controls_ready)) {
            const int option = atomic_load_explicit(&requested_control_option[view], memory_order_relaxed);
            if (view == LCD_CONTROL_OVERVIEW) {
                target = option == LCD_CONTROL_ITEM_LIGHT ? LIGHT_PAGE : MOTOR_PAGE;
                if (target == MOTOR_PAGE) {
                    atomic_store_explicit(&requested_control_option[LCD_CONTROL_MOTOR], LCD_MOTOR_ITEM_STOP,
                                          memory_order_relaxed);
                }
            } else if (view == LCD_CONTROL_LIGHT) {
                command = option == LCD_LIGHT_ITEM_ON ? LCD_COMMAND_LIGHT_ON : LCD_COMMAND_LIGHT_OFF;
            } else {
                static const lcd_command_t motor_commands[] = {
                    [LCD_MOTOR_ITEM_STOP] = LCD_COMMAND_MOTOR_STOP,
                    [LCD_MOTOR_ITEM_FORWARD] = LCD_COMMAND_MOTOR_FORWARD,
                    [LCD_MOTOR_ITEM_REVERSE] = LCD_COMMAND_MOTOR_REVERSE,
                };
                command = motor_commands[option];
            }
        }
        break;
    case LCD_NAV_BACK:
        if (page == LIGHT_PAGE || page == MOTOR_PAGE) {
            target = CONTROL_PAGE;
            if (page == MOTOR_PAGE) {
                command = LCD_COMMAND_MOTOR_STOP;
            }
        } else {
            target = in_audio_pages ? ANIMATION_PAGE : DASHBOARD_PAGE;
        }
        break;
    }
    atomic_store_explicit(&requested_page, target, memory_order_relaxed);
    return command;
}

void lcd_request_hold(bool forward, bool repeat)
{
    const int page = atomic_load_explicit(&requested_page, memory_order_relaxed);
    if (page == VOLUME_PAGE) {
        iis_audio_step_volume(forward);
    } else if (page == CONTROL_PAGE && !repeat) {
        move_control_option(LCD_CONTROL_OVERVIEW, forward ? 1 : -1);
    } else if (page == PLAYBACK_PAGE && !repeat) {
        const int option = atomic_load_explicit(&requested_audio_option, memory_order_relaxed);
        const int step = forward ? 1 : -1;
        const int next_option = (option + step + LCD_AUDIO_ROLLER_ROWS) % LCD_AUDIO_ROLLER_ROWS;
        atomic_store_explicit(&requested_audio_option, next_option, memory_order_relaxed);
    }
}

static uint32_t lcd_ticks_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void align_redraw_area(lv_event_t *event)
{
    // On ESP32 an i80 DMA transfer must contain a whole number of 32-bit words.
    lv_area_t *area = lv_event_get_param(event);
    area->x1 &= ~1;
    area->x2 |= 1;
}

static void flush_pixels(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    lcd_transfer_t *transfer = lv_display_get_user_data(display);
    if (transfer->status == ESP_OK) {
        const uint32_t count = lv_area_get_width(area) * lv_area_get_height(area);
        lv_draw_sw_rgb565_swap(pixels, count);
        transfer->status = esp_lcd_panel_draw_bitmap(transfer->panel, area->x1, area->y1,
                                                     area->x2 + 1, area->y2 + 1, pixels);
        if (transfer->status == ESP_OK) {
            // Wait for DMA before returning the draw buffer to LVGL.
            transfer->status = esp_lcd_panel_io_tx_param(transfer->io, LCD_CMD_NOP, NULL, 0);
        }
    }
    lv_display_flush_ready(display);
}

static lv_obj_t *create_reading(lv_obj_t *screen, int y)
{
    lv_obj_t *label = lv_label_create(screen);
    lv_obj_set_pos(label, VALUE_X, y);
    lv_obj_set_width(label, VALUE_WIDTH);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_color(label, lv_color_black(), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_label_set_text(label, "--");
    return label;
}

static void set_reading(lv_obj_t *label, bool valid, double value, int decimal_places)
{
    char text[16];
    int length = valid && isfinite(value) ? snprintf(text, sizeof(text), "%.*f", decimal_places, value) : -1;
    const char *reading = length >= 0 && (size_t)length < sizeof(text) ? text : "--";
    if (strcmp(reading, lv_label_get_text(label)) != 0) {
        lv_label_set_text(label, reading);
    }
}

static void refresh_environment(lv_timer_t *timer)
{
    const dashboard_t *dashboard = lv_timer_get_user_data(timer);
    const lcd_environment_t sample = dashboard->read();
    set_reading(dashboard->temperature, sample.aht20_valid, sample.temperature_c, 1);
    set_reading(dashboard->humidity, sample.aht20_valid, sample.humidity_pct, 1);
    set_reading(dashboard->illuminance, sample.bh1750_valid, sample.illuminance_lx, 0);
}

static void create_splash(lv_obj_t *screen)
{
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_t *image = lv_image_create(screen);
    lv_image_set_src(image, &startup_logo);
    lv_obj_center(image);
}

static dashboard_t create_dashboard(lv_obj_t *screen, lcd_read_environment_t read)
{
    lv_obj_t *image = lv_image_create(screen);
    lv_image_set_src(image, &background);
    return (dashboard_t){
        .read = read,
        .temperature = create_reading(screen, 43),
        .humidity = create_reading(screen, 67),
        .illuminance = create_reading(screen, 91),
    };
}

static lv_obj_t *create_trend_label(lv_obj_t *screen, uint32_t color)
{
    lv_obj_t *label = lv_label_create(screen);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

static void update_trend(trend_t *trend, int sensor, int32_t value, uint32_t missed)
{
    const trend_style_t *style = &trend_styles[sensor];
    while (missed > 0) {
        lv_chart_set_next_value(trend->chart, trend->series, LV_CHART_POINT_NONE);
        --missed;
    }
    lv_chart_set_next_value(trend->chart, trend->series, value);

    const int32_t *points = lv_chart_get_series_y_array(trend->chart, trend->series);
    int32_t low = INT32_MAX;
    int32_t high = INT32_MIN;
    for (unsigned i = 0; i < HISTORY_POINTS; ++i) {
        const int32_t point = points[i];
        if (point != LV_CHART_POINT_NONE) {
            low = LV_MIN(low, point);
            high = LV_MAX(high, point);
        }
    }
    if (low == INT32_MAX) {
        low = 0;
        high = style->default_high;
    } else {
        const int32_t padding = LV_MAX(style->padding, (high - low) / 10);
        low -= padding;
        high += padding;
        if (sensor != TEMPERATURE) {
            low = LV_MAX(0, low);
        }
        if (sensor == HUMIDITY) {
            high = LV_MIN(1000, high);
        }
    }
    lv_chart_set_axis_range(trend->chart, LV_CHART_AXIS_PRIMARY_Y, low, high);

    const int decimals = style->scale == 10 ? 1 : 0;
    char text[20];
    for (int i = 0; i < PLOT_Y_TICKS; ++i) {
        const double tick = (high - (double)(high - low) * i / (PLOT_Y_TICKS - 1)) / style->scale;
        snprintf(text, sizeof(text), "%.*f", decimals, tick);
        lv_label_set_text(trend->y_labels[i], text);
    }
    if (value == LV_CHART_POINT_NONE) {
        lv_label_set_text(trend->reading, "--");
    } else {
        snprintf(text, sizeof(text), "%.*f", decimals, (double)value / style->scale);
        lv_label_set_text(trend->reading, text);
    }
}

static lv_obj_t *create_trend_page(trend_t *trend, int sensor)
{
    const trend_style_t *style = &trend_styles[sensor];
    lv_obj_t *screen = lv_obj_create(NULL);
    if (!screen) {
        return NULL;
    }
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0xf8fafb), 0);

    lv_obj_t *title = create_trend_label(screen, 0x203040);
    lv_label_set_text_fmt(title, "%s (%s)", style->title, style->unit);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 16, 11);

    trend->reading = create_trend_label(screen, style->color);
    lv_obj_align(trend->reading, LV_ALIGN_TOP_RIGHT, -16, 11);

    lv_obj_t *chart = lv_chart_create(screen);
    if (!chart) {
        return NULL;
    }
    trend->chart = chart;
    lv_obj_set_pos(chart, PLOT_X, PLOT_Y);
    lv_obj_set_size(chart, PLOT_WIDTH, PLOT_HEIGHT);
    lv_obj_set_style_pad_all(chart, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(chart, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(chart, lv_color_hex(0xa2aeb9), LV_PART_MAIN);
    lv_obj_set_style_radius(chart, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(chart, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_line_color(chart, lv_color_hex(0xa2aeb9), LV_PART_MAIN);
    lv_obj_set_style_line_width(chart, 1, LV_PART_MAIN);
    lv_obj_set_style_line_width(chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(chart, 3, 3, LV_PART_INDICATOR);
    lv_obj_remove_flag(chart, LV_OBJ_FLAG_SCROLLABLE);
    lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
    lv_chart_set_update_mode(chart, LV_CHART_UPDATE_MODE_SHIFT);
    lv_chart_set_point_count(chart, HISTORY_POINTS);
    lv_chart_set_div_line_count(chart, PLOT_Y_TICKS, PLOT_X_TICKS);
    trend->series = lv_chart_add_series(chart, lv_color_hex(style->color), LV_CHART_AXIS_PRIMARY_Y);
    if (!trend->series) {
        return NULL;
    }

    for (int i = 0; i < PLOT_Y_TICKS; ++i) {
        lv_obj_t *label = create_trend_label(screen, 0x536475);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_width(label, PLOT_X - 10);
        lv_obj_set_pos(label, 3, PLOT_Y + (PLOT_HEIGHT - 1) * i / (PLOT_Y_TICKS - 1) - 8);
        trend->y_labels[i] = label;
    }
    for (int i = 0; i < PLOT_X_TICKS; ++i) {
        lv_obj_t *label = create_trend_label(screen, 0x536475);
        lv_label_set_text_fmt(label, "%ds", HISTORY_SECONDS * i / (PLOT_X_TICKS - 1) - HISTORY_SECONDS);
        lv_obj_set_width(label, 36);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(label, PLOT_X + (PLOT_WIDTH - 1) * i / (PLOT_X_TICKS - 1) - 18,
                       PLOT_Y + PLOT_HEIGHT + 5);
    }
    update_trend(trend, sensor, LV_CHART_POINT_NONE, 0);
    return screen;
}

static int32_t chart_value(bool valid, double value, double min, double max, int scale)
{
    if (!valid || !isfinite(value) || value < min || value > max) {
        return LV_CHART_POINT_NONE;
    }
    return (int32_t)lround(value * scale);
}

static void record_history(lv_timer_t *timer)
{
    history_t *history = lv_timer_get_user_data(timer);
    const uint32_t elapsed = lv_tick_elaps(history->last_tick) / HISTORY_INTERVAL_MS;
    if (elapsed == 0) {
        return;
    }
    history->last_tick += elapsed * HISTORY_INTERVAL_MS;

    const lcd_environment_t sample = history->read();
    const bool fresh = sample.sequence != 0 && sample.sequence != history->last_sequence;
    history->last_sequence = sample.sequence;
    const int32_t points[TREND_COUNT] = {
        [TEMPERATURE] = chart_value(fresh && sample.aht20_valid, sample.temperature_c, -50, 150,
                                    trend_styles[TEMPERATURE].scale),
        [HUMIDITY] = chart_value(fresh && sample.aht20_valid, sample.humidity_pct, 0, 100,
                                 trend_styles[HUMIDITY].scale),
        [ILLUMINANCE] = chart_value(fresh && sample.bh1750_valid, sample.illuminance_lx, 0, 65535,
                                     trend_styles[ILLUMINANCE].scale),
    };
    for (int i = 0; i < TREND_COUNT; ++i) {
        update_trend(&history->trends[i], i, points[i], LV_MIN(elapsed, HISTORY_POINTS) - 1);
    }
}

static int show_requested_page(lv_obj_t *const pages[], int current_page)
{
    const int page = atomic_load_explicit(&requested_page, memory_order_relaxed);
    if (page == current_page) {
        return current_page;
    }
    lv_screen_load(pages[page]);
    static const char *const page_names[PAGE_COUNT] = {
        [SPLASH_PAGE] = "开屏",
        [DASHBOARD_PAGE] = "奶蛙",
        [WEATHER_PAGE] = "天气预报",
        [CONTROL_PAGE] = "控制",
        [ANIMATION_PAGE] = "GIF",
        [VOLUME_PAGE] = "音量",
        [PLAYBACK_PAGE] = "播放选择",
        [LIGHT_PAGE] = "灯光",
        [MOTOR_PAGE] = "电机",
    };
    const char *name = page_names[page];
    if (page >= FIRST_TREND_PAGE && page < VOLUME_PAGE) {
        name = trend_styles[page - FIRST_TREND_PAGE].title;
    }
    ESP_LOGI(TAG, "LCD page: %s", name);
    return page;
}

void lcd_run_environment(lcd_read_environment_t read_environment)
{
    const esp_lcd_i80_bus_config_t bus_config = {
        .dc_gpio_num = GPIO_NUM_26,
        .wr_gpio_num = GPIO_NUM_18,
        .clk_src = LCD_CLK_SRC_DEFAULT,
        // FPC pins 11 through 18, DB0 through DB7.
        .data_gpio_nums = {GPIO_NUM_23, GPIO_NUM_27, GPIO_NUM_25, GPIO_NUM_2,
                           GPIO_NUM_12, GPIO_NUM_33, GPIO_NUM_5, GPIO_NUM_15},
        .bus_width = 8,
        .max_transfer_bytes = LCD_STRIP_BYTES,
    };
    const esp_lcd_panel_io_i80_config_t io_config = {
        .cs_gpio_num = -1, // FPC CSX is tied to GND and RDX is pulled high.
        .pclk_hz = LCD_WRITE_HZ,
        .trans_queue_depth = 1,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .dc_levels = {.dc_cmd_level = 0, .dc_data_level = 1},
    };
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = -1, // FPC RESX shares ESP32 EN. Use SWRESET in firmware.
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        .bits_per_pixel = 16,
    };
    esp_err_t ret = ESP_OK;
    esp_lcd_i80_bus_handle_t bus = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_handle_t panel = NULL;
    uint8_t *strip = NULL;
    lv_display_t *display = NULL;
    lv_timer_t *environment_timer = NULL;
    lv_timer_t *history_timer = NULL;
    lcd_animation_page_t animation_page = {0};
    bool lvgl_started = false;
    ESP_GOTO_ON_FALSE((uintptr_t)startup_logo_end - (uintptr_t)startup_logo_start == startup_logo.data_size,
                      ESP_ERR_INVALID_SIZE, done, TAG, "unexpected startup logo size");
    ESP_GOTO_ON_FALSE((uintptr_t)dashboard_end - (uintptr_t)dashboard_start == background.data_size,
                      ESP_ERR_INVALID_SIZE, done, TAG, "unexpected dashboard image size");
    ESP_GOTO_ON_ERROR(esp_lcd_new_i80_bus(&bus_config, &bus), done, TAG, "create i80 bus");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_io_i80(bus, &io_config, &io), done, TAG, "create LCD I/O");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_st7789(io, &panel_config, &panel), done, TAG, "create ST7789 panel");
    strip = esp_lcd_i80_alloc_draw_buffer(io, LCD_STRIP_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_GOTO_ON_FALSE(strip, ESP_ERR_NO_MEM, done, TAG, "allocate LCD strip");

    ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(panel), done, TAG, "reset panel");
    // Sleep out must follow a software reset by at least 120 ms.
    vTaskDelay(pdMS_TO_TICKS(150) + 1);
    ESP_GOTO_ON_ERROR(esp_lcd_panel_init(panel), done, TAG, "initialize panel");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_swap_xy(panel, true), done, TAG, "swap LCD axes for landscape");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_mirror(panel, true, false), done, TAG, "set landscape direction");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_set_gap(panel, LCD_X_OFFSET, LCD_Y_OFFSET), done, TAG, "set panel offsets");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_invert_color(panel, LCD_INVERT_COLORS), done, TAG, "set panel inversion");

    lv_init();
    lvgl_started = true;
    lv_tick_set_cb(lcd_ticks_ms);
    display = lv_display_create(LCD_WIDTH, LCD_HEIGHT);
    ESP_GOTO_ON_FALSE(display, ESP_ERR_NO_MEM, done, TAG, "create LVGL display");
    lcd_transfer_t transfer = {.io = io, .panel = panel, .status = ESP_OK};
    lv_display_set_user_data(display, &transfer);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, strip, NULL, LCD_STRIP_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(display, align_redraw_area, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_display_set_flush_cb(display, flush_pixels);

    lv_obj_t *splash = lv_display_get_screen_active(display);
    create_splash(splash);
    lv_refr_now(display);
    ESP_GOTO_ON_ERROR(transfer.status, done, TAG, "draw startup logo");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), done, TAG, "enable display");
    ESP_LOGI(TAG, "LCD page: 开屏 (%dx%d landscape)", LCD_WIDTH, LCD_HEIGHT);

    lv_obj_t *pages[PAGE_COUNT] = {[SPLASH_PAGE] = splash};
    pages[DASHBOARD_PAGE] = lv_obj_create(NULL);
    ESP_GOTO_ON_FALSE(pages[DASHBOARD_PAGE], ESP_ERR_NO_MEM, done, TAG, "create dashboard page");
    dashboard_t dashboard = create_dashboard(pages[DASHBOARD_PAGE], read_environment);
    history_t history = {.read = read_environment};
    for (int i = 0; i < TREND_COUNT; ++i) {
        pages[FIRST_TREND_PAGE + i] = create_trend_page(&history.trends[i], i);
        ESP_GOTO_ON_FALSE(pages[FIRST_TREND_PAGE + i], ESP_ERR_NO_MEM, done, TAG, "create history page %d", i + 1);
    }
    lcd_weather_page_t weather_page = {0};
    pages[WEATHER_PAGE] = lcd_weather_page_create(&weather_page);
    ESP_GOTO_ON_FALSE(pages[WEATHER_PAGE], ESP_ERR_NO_MEM, done, TAG, "create weather page");
    pages[ANIMATION_PAGE] = lcd_animation_page_create(&animation_page);
    ESP_GOTO_ON_FALSE(pages[ANIMATION_PAGE], ESP_ERR_NO_MEM, done, TAG, "create animation page");
    lcd_volume_page_t volume_page;
    pages[VOLUME_PAGE] = lcd_volume_page_create(&volume_page);
    ESP_GOTO_ON_FALSE(pages[VOLUME_PAGE], ESP_ERR_NO_MEM, done, TAG, "create volume page");
    lv_obj_t *playback_roller;
    pages[PLAYBACK_PAGE] = lcd_playback_page_create(
        &playback_roller, atomic_load_explicit(&requested_audio_option, memory_order_relaxed));
    ESP_GOTO_ON_FALSE(pages[PLAYBACK_PAGE], ESP_ERR_NO_MEM, done, TAG, "create playback page");
    lcd_control_page_t control_pages[LCD_CONTROL_VIEW_COUNT];
    pages[CONTROL_PAGE] = lcd_control_page_create(&control_pages[LCD_CONTROL_OVERVIEW], LCD_CONTROL_OVERVIEW);
    pages[LIGHT_PAGE] = lcd_control_page_create(&control_pages[LCD_CONTROL_LIGHT], LCD_CONTROL_LIGHT);
    pages[MOTOR_PAGE] = lcd_control_page_create(&control_pages[LCD_CONTROL_MOTOR], LCD_CONTROL_MOTOR);
    ESP_GOTO_ON_FALSE(pages[CONTROL_PAGE] && pages[LIGHT_PAGE] && pages[MOTOR_PAGE],
                      ESP_ERR_NO_MEM, done, TAG, "create device controls");
    environment_timer = lv_timer_create(refresh_environment, ENV_REFRESH_MS, &dashboard);
    ESP_GOTO_ON_FALSE(environment_timer, ESP_ERR_NO_MEM, done, TAG, "create environment timer");
    history.last_tick = lv_tick_get();
    history_timer = lv_timer_create(record_history, HISTORY_INTERVAL_MS, &history);
    ESP_GOTO_ON_FALSE(history_timer, ESP_ERR_NO_MEM, done, TAG, "create history timer");
    refresh_environment(environment_timer);
    atomic_store(&controls_ready, true);

    int current_page = SPLASH_PAGE;
    uint32_t last_weather_tick = 0;
    while (transfer.status == ESP_OK) {
        const int next_page = show_requested_page(pages, current_page);
        if (next_page != current_page) {
            if (current_page == ANIMATION_PAGE) {
                lcd_animation_page_stop(&animation_page);
            }
            if (next_page == ANIMATION_PAGE) {
                lcd_animation_page_start(&animation_page);
            }
        }
        if (next_page == WEATHER_PAGE &&
            (next_page != current_page || lv_tick_elaps(last_weather_tick) >= WEATHER_PAGE_TICK_MS)) {
            lcd_weather_page_update(&weather_page);
            last_weather_tick = lv_tick_get();
        }
        if (next_page == VOLUME_PAGE) {
            lcd_volume_page_update(&volume_page);
        } else if (next_page == PLAYBACK_PAGE) {
            lcd_playback_page_select(playback_roller,
                                     atomic_load_explicit(&requested_audio_option, memory_order_relaxed));
        }
        const lcd_control_view_t view = get_control_view(next_page);
        if (view != LCD_CONTROL_VIEW_COUNT) {
            lcd_control_page_update(&control_pages[view],
                                    atomic_load_explicit(&requested_control_option[view], memory_order_relaxed));
        }
        current_page = next_page;
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
    }
    ret = transfer.status;

done:
    atomic_store(&controls_ready, false);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "LCD dashboard stopped: %s", esp_err_to_name(ret));
    }
    if (environment_timer) {
        lv_timer_delete(environment_timer);
    }
    if (history_timer) {
        lv_timer_delete(history_timer);
    }
    lcd_animation_page_stop(&animation_page);
    if (display) {
        lv_display_delete(display);
    }
    if (lvgl_started) {
        lv_deinit();
    }
    if (panel) {
        esp_lcd_panel_del(panel);
    }
    if (io) {
        esp_lcd_panel_io_del(io);
    }
    free(strip);
    if (bus) {
        esp_lcd_del_i80_bus(bus);
    }
}
