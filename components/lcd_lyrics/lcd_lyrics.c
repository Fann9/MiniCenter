/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_lyrics.h"

#include <stdlib.h>
#include <string.h>

#include "bt_speaker.h"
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
#define LCD_Y_OFFSET 35
#define LCD_STRIP_BYTES (LCD_WIDTH * 8 * 2)
#define LCD_WRITE_HZ 4000000
#define TITLE_POLL_MS 700

typedef struct {
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_handle_t panel;
    esp_err_t status;
} lcd_transfer_t;

static const char *const TAG = "lcd_lyrics";
LV_FONT_DECLARE(lcd_lyrics_font);

static uint32_t ticks_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void align_redraw_area(lv_event_t *event)
{
    // The ESP32 i80 DMA transfers whole 32-bit words.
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
            // Wait for DMA before returning the buffer to LVGL.
            transfer->status = esp_lcd_panel_io_tx_param(transfer->io, LCD_CMD_NOP, NULL, 0);
        }
    }
    lv_display_flush_ready(display);
}

static lv_obj_t *create_label(lv_obj_t *screen, uint32_t color)
{
    lv_obj_t *label = lv_label_create(screen);
    lv_obj_set_style_text_font(label, &lcd_lyrics_font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
    return label;
}

static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) {
        lv_label_set_text(label, text);
    }
}

void lcd_lyrics_task(void *arg)
{
    const esp_lcd_i80_bus_config_t bus_config = {
        .dc_gpio_num = GPIO_NUM_26,
        .wr_gpio_num = GPIO_NUM_18,
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .data_gpio_nums = {GPIO_NUM_23, GPIO_NUM_27, GPIO_NUM_25, GPIO_NUM_2,
                           GPIO_NUM_12, GPIO_NUM_33, GPIO_NUM_5, GPIO_NUM_15},
        .bus_width = 8,
        .max_transfer_bytes = LCD_STRIP_BYTES,
    };
    const esp_lcd_panel_io_i80_config_t io_config = {
        .cs_gpio_num = -1, // CSX is wired to ground.
        .pclk_hz = LCD_WRITE_HZ,
        .trans_queue_depth = 1,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .dc_levels = {.dc_cmd_level = 0, .dc_data_level = 1},
    };
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = -1, // The panel reset pin shares ESP32 EN.
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        .bits_per_pixel = 16,
    };
    esp_err_t ret;
    esp_lcd_i80_bus_handle_t bus = NULL;
    lcd_transfer_t transfer = {.status = ESP_OK};
    uint8_t *strip = NULL;
    lv_display_t *display = NULL;
    bool lvgl_started = false;

    ESP_GOTO_ON_ERROR(esp_lcd_new_i80_bus(&bus_config, &bus), done, TAG, "create i80 bus");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_io_i80(bus, &io_config, &transfer.io), done, TAG, "create panel I/O");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_st7789(transfer.io, &panel_config, &transfer.panel), done, TAG, "create ST7789");
    strip = esp_lcd_i80_alloc_draw_buffer(transfer.io, LCD_STRIP_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_GOTO_ON_FALSE(strip, ESP_ERR_NO_MEM, done, TAG, "allocate drawing strip");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(transfer.panel), done, TAG, "reset panel");
    vTaskDelay(pdMS_TO_TICKS(150) + 1);
    ESP_GOTO_ON_ERROR(esp_lcd_panel_init(transfer.panel), done, TAG, "initialize panel");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_swap_xy(transfer.panel, true), done, TAG, "rotate panel axes");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_mirror(transfer.panel, true, false), done, TAG, "set landscape direction");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_set_gap(transfer.panel, 0, LCD_Y_OFFSET), done, TAG, "set panel offsets");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_invert_color(transfer.panel, true), done, TAG, "set panel inversion");

    lv_init();
    lvgl_started = true;
    lv_tick_set_cb(ticks_ms);
    display = lv_display_create(LCD_WIDTH, LCD_HEIGHT);
    ESP_GOTO_ON_FALSE(display, ESP_ERR_NO_MEM, done, TAG, "create LVGL display");
    lv_display_set_user_data(display, &transfer);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, strip, NULL, LCD_STRIP_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(display, align_redraw_area, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_display_set_flush_cb(display, flush_pixels);

    lv_obj_t *screen = lv_display_get_screen_active(display);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_t *line = create_label(screen, 0x161616);
    lv_obj_set_width(line, LCD_WIDTH - 32);
    lv_obj_set_style_max_height(line, 105, LV_PART_MAIN);
    lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_line_space(line, 5, LV_PART_MAIN);
    lv_label_set_long_mode(line, LV_LABEL_LONG_WRAP);
    lv_obj_center(line);
    lv_label_set_text(line, "等待蓝牙连接");
    lv_obj_t *volume = create_label(screen, 0x747474);
    lv_obj_align(volume, LV_ALIGN_BOTTOM_RIGHT, -14, -10);
    lv_label_set_text_fmt(volume, "%d%%", iis_audio_get_volume());
    lv_refr_now(display);
    ESP_GOTO_ON_ERROR(transfer.status, done, TAG, "draw lyrics page");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_disp_on_off(transfer.panel, true), done, TAG, "turn on display");
    ESP_LOGI(TAG, "Lyrics display ready (%d x %d) on Core %d",
             LCD_WIDTH, LCD_HEIGHT, (int)xPortGetCoreID());

    int displayed_volume = iis_audio_get_volume();
    uint32_t last_poll = 0;
    bool was_playing = false;
    while (transfer.status == ESP_OK) {
        const bt_speaker_playback_t player = bt_speaker_get_playback();
        if (player.playing && (!was_playing || lv_tick_elaps(last_poll) >= TITLE_POLL_MS)) {
            last_poll = lv_tick_get();
            bt_speaker_request_title();
        }
        was_playing = player.playing;
        if (!player.connected) {
            set_text(line, "等待蓝牙连接");
        } else if (player.text[0]) {
            set_text(line, player.text);
        } else {
            set_text(line, player.playing ? "等待歌词" : "等待播放");
        }
        const int current_volume = iis_audio_get_volume();
        if (displayed_volume != current_volume) {
            lv_label_set_text_fmt(volume, "%d%%", current_volume);
            displayed_volume = current_volume;
        }
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(40) + 1);
    }
    ret = transfer.status;

done:
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Lyrics display stopped: %s", esp_err_to_name(ret));
    }
    if (display) {
        lv_display_delete(display);
    }
    if (lvgl_started) {
        lv_deinit();
    }
    if (transfer.panel) {
        esp_lcd_panel_del(transfer.panel);
    }
    if (transfer.io) {
        esp_lcd_panel_io_del(transfer.io);
    }
    free(strip);
    if (bus) {
        esp_lcd_del_i80_bus(bus);
    }
    vTaskDelete(NULL);
}
