/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_lyrics.h"
#include "lcd_player_lrc.h"
#include "lcd_player_page.h"

#include <stdatomic.h>
#include <stdlib.h>

#include "bt_speaker.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_i80.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "iis_voice.h"
#include "lvgl.h"
#include "wifi_clock.h"

#define LCD_WIDTH 320
#define LCD_HEIGHT 170
#define LCD_Y_OFFSET 35
#define LCD_STRIP_ROWS 8
#define LCD_STRIP_BYTES (LCD_WIDTH * LCD_STRIP_ROWS * sizeof(uint16_t))
#define LCD_WRITE_HZ 10000000
#define LCD_REFR_PERIOD_MS 16
#define LCD_MIN_SLEEP_MS 2
#define LCD_MAX_SLEEP_MS 10
#define LIVE_METADATA_POLL_MS 700
#define TRACK_METADATA_POLL_MS 1500
#define PROGRESS_POLL_MS 2000
#define PLAYER_UPDATE_MS 50
#define SECONDS_PER_DAY 86400U
#define LRC_PATH "/voice/lyrics.lrc"

typedef struct {
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_handle_t panel;
    SemaphoreHandle_t dma_done;
    esp_err_t status;
    bool flush_pending;
} lcd_transfer_t;

static const char *const TAG = "lcd_lyrics";
static atomic_bool volume_requested;
static atomic_uint clock_offset;
static portMUX_TYPE environment_lock = portMUX_INITIALIZER_UNLOCKED;

typedef struct {
    bool valid;
    int temperature;
    int humidity;
} environment_reading_t;

static environment_reading_t environment;

void lcd_lyrics_set_environment(bool valid, int temperature, int humidity)
{
    taskENTER_CRITICAL(&environment_lock);
    environment = (environment_reading_t){valid, temperature, humidity};
    taskEXIT_CRITICAL(&environment_lock);
}

static unsigned seconds_since_boot_today(void)
{
    return (unsigned)(esp_timer_get_time() / 1000000 % SECONDS_PER_DAY);
}

void lcd_lyrics_set_clock(unsigned minutes)
{
    const unsigned offset = (minutes * 60 + SECONDS_PER_DAY - seconds_since_boot_today()) % SECONDS_PER_DAY;
    atomic_store(&clock_offset, offset + 1);
}

void lcd_lyrics_request_volume(void)
{
    atomic_store(&volume_requested, true);
}

static void update_top_row(const lcd_player_page_t *page)
{
    taskENTER_CRITICAL(&environment_lock);
    const environment_reading_t sample = environment;
    taskEXIT_CRITICAL(&environment_lock);
    const unsigned anchor = atomic_load(&clock_offset);
    const int minutes = anchor ? (int)((anchor - 1 + seconds_since_boot_today()) % SECONDS_PER_DAY / 60) :
                                wifi_clock_get_minutes();
    lcd_player_set_top_row(page, minutes, sample.valid, sample.temperature, sample.humidity);
}

static uint32_t ticks_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void wake_lcd_task(void *task)
{
    xTaskNotifyGive((TaskHandle_t)task);
}

static void align_redraw_area(lv_event_t *event)
{
    // The ESP32 i80 DMA transfers whole 32-bit words.
    lv_area_t *area = lv_event_get_param(event);
    area->x1 &= ~1;
    area->x2 |= 1;
}

static void refresh_animations(lv_event_t *event)
{
    // Draw using animation positions for this frame, even if their timer has not run yet.
    lv_anim_refr_now();
}

static bool IRAM_ATTR on_dma_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event, void *ctx)
{
    lcd_transfer_t *transfer = ctx;
    BaseType_t task_woken = pdFALSE;
    xSemaphoreGiveFromISR(transfer->dma_done, &task_woken);
    return task_woken == pdTRUE;
}

static void wait_for_flush(lv_display_t *display)
{
    lcd_transfer_t *transfer = lv_display_get_user_data(display);
    if (transfer->flush_pending) {
        xSemaphoreTake(transfer->dma_done, portMAX_DELAY);
        transfer->flush_pending = false;
    }
}

static void flush_pixels(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    lcd_transfer_t *transfer = lv_display_get_user_data(display);
    if (transfer->status == ESP_OK) {
        transfer->status = esp_lcd_panel_draw_bitmap(transfer->panel, area->x1, area->y1,
                                                     area->x2 + 1, area->y2 + 1, pixels);
        transfer->flush_pending = transfer->status == ESP_OK;
    }
}

void lcd_lyrics_task(void *arg)
{
    lcd_transfer_t transfer = {.status = ESP_OK};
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
        .on_color_trans_done = on_dma_done,
        .user_ctx = &transfer,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .dc_levels = {.dc_cmd_level = 0, .dc_data_level = 1},
        // Swap RGB565 bytes while the ESP32 driver prepares its DMA buffer.
        .flags = {.swap_color_bytes = true},
    };
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = -1, // The panel reset pin shares ESP32 EN.
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        .bits_per_pixel = 16,
    };
    esp_err_t ret;
    esp_lcd_i80_bus_handle_t bus = NULL;
    esp_timer_handle_t wake_timer = NULL;
    uint8_t *strip_a = NULL;
    uint8_t *strip_b = NULL;
    lv_display_t *display = NULL;
    bool lvgl_started = false;
    lcd_player_page_t page = {0};
    lcd_lrc_t lrc = {0};

    transfer.dma_done = xSemaphoreCreateBinary();
    ESP_GOTO_ON_FALSE(transfer.dma_done, ESP_ERR_NO_MEM, done, TAG, "create LCD DMA semaphore");
    ESP_GOTO_ON_ERROR(esp_lcd_new_i80_bus(&bus_config, &bus), done, TAG, "create i80 bus");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_io_i80(bus, &io_config, &transfer.io), done, TAG, "create panel I/O");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_st7789(transfer.io, &panel_config, &transfer.panel), done, TAG, "create ST7789");
    strip_a = esp_lcd_i80_alloc_draw_buffer(transfer.io, LCD_STRIP_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_GOTO_ON_FALSE(strip_a, ESP_ERR_NO_MEM, done, TAG, "allocate first LCD drawing strip");
    strip_b = esp_lcd_i80_alloc_draw_buffer(transfer.io, LCD_STRIP_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_GOTO_ON_FALSE(strip_b, ESP_ERR_NO_MEM, done, TAG, "allocate second LCD drawing strip");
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
    lv_display_set_buffers(display, strip_a, strip_b, LCD_STRIP_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(display, align_redraw_area, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_display_add_event_cb(display, refresh_animations, LV_EVENT_REFR_START, NULL);
    lv_display_set_flush_cb(display, flush_pixels);
    lv_display_set_flush_wait_cb(display, wait_for_flush);
    lv_timer_set_period(lv_display_get_refr_timer(display), LCD_REFR_PERIOD_MS);
    lv_timer_t *animation_timer = lv_anim_get_timer();
    if (animation_timer) {
        lv_timer_set_period(animation_timer, LCD_REFR_PERIOD_MS);
    }
    const esp_timer_create_args_t wake_timer_args = {
        .callback = wake_lcd_task,
        .arg = xTaskGetCurrentTaskHandle(),
        .name = "lcd_wake",
    };
    ESP_GOTO_ON_ERROR(esp_timer_create(&wake_timer_args, &wake_timer), done, TAG, "create LCD wake timer");

    lcd_player_page_init(&page, lv_display_get_screen_active(display));
    lcd_lrc_load(&lrc, LRC_PATH);
    update_top_row(&page);
    lv_refr_now(display);
    wait_for_flush(display);
    ESP_GOTO_ON_ERROR(transfer.status, done, TAG, "draw lyrics page");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_disp_on_off(transfer.panel, true), done, TAG, "turn on display");
    ESP_LOGI(TAG, "Lyrics display ready (%d x %d) on Core %d",
             LCD_WIDTH, LCD_HEIGHT, (int)xPortGetCoreID());

    int displayed_volume = iis_audio_get_volume();
    uint32_t last_ui_update = lv_tick_get() - PLAYER_UPDATE_MS;
    uint32_t last_track_request = lv_tick_get() - TRACK_METADATA_POLL_MS;
    uint32_t last_progress_request = 0;
    bool was_connected = false;
    bool was_playing = false;
    while (transfer.status == ESP_OK) {
        const uint32_t now = lv_tick_get();
        if (now - last_ui_update >= PLAYER_UPDATE_MS) {
            last_ui_update = now;
            const bt_speaker_playback_t player = bt_speaker_get_playback();
            const char *current = player.text;
            const char *next = "";
            const bool has_timed_lyrics = lcd_lrc_get_lines(&lrc, LRC_PATH, &player, &current, &next);
            const uint32_t metadata_interval = player.playing && !has_timed_lyrics ?
                                               LIVE_METADATA_POLL_MS : TRACK_METADATA_POLL_MS;
            const bool regular_poll = (player.playing || !player.artist[0]) &&
                                      (!was_connected || (player.playing && !was_playing) ||
                                       now - last_track_request >= metadata_interval);
            if (player.connected && (regular_poll || player.metadata_retry_due)) {
                if (bt_speaker_request_metadata() == ESP_OK) {
                    last_track_request = now;
                }
            }
            if (player.connected && (!was_connected || was_playing != player.playing ||
                    now - last_progress_request >= PROGRESS_POLL_MS)) {
                last_progress_request = now;
                bt_speaker_request_progress();
            }
            was_connected = player.connected;
            was_playing = player.playing;
            lcd_player_set_playback(&page, &player, current, next);
            update_top_row(&page);

            const int current_volume = iis_audio_get_volume();
            if (atomic_exchange(&volume_requested, false) || displayed_volume != current_volume) {
                lcd_player_show_volume(&page, current_volume);
                displayed_volume = current_volume;
            }
        }
        const uint32_t next_timer_ms = lv_timer_handler();
        ESP_GOTO_ON_ERROR(transfer.status, done, TAG, "refresh lyrics page");

        // Keep LVGL's wake-up precise without increasing the system tick rate.
        const uint32_t sleep_ms = LV_CLAMP(LCD_MIN_SLEEP_MS, next_timer_ms, LCD_MAX_SLEEP_MS);
        ESP_GOTO_ON_ERROR(esp_timer_start_once(wake_timer, sleep_ms * 1000), done, TAG, "arm LCD wake timer");
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    ret = transfer.status;

done:
    lcd_lrc_release(&lrc);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Lyrics display stopped: %s", esp_err_to_name(ret));
    }
    if (wake_timer) {
        esp_timer_stop(wake_timer);
        esp_timer_delete(wake_timer);
    }
    if (display) {
        wait_for_flush(display);
        lcd_player_page_deinit(&page);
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
    free(strip_b);
    free(strip_a);
    if (bus) {
        esp_lcd_del_i80_bus(bus);
    }
    if (transfer.dma_done) {
        vSemaphoreDelete(transfer.dma_done);
    }
    vTaskDelete(NULL);
}
