/* SPDX-License-Identifier: CC0-1.0 */

#include "lcd_color_test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_i80.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define LCD_WIDTH 170
#define LCD_HEIGHT 320
#define LCD_X_OFFSET 35
#define LCD_Y_OFFSET 0
#define LCD_INVERT_COLORS true
#define LCD_STRIP_ROWS 8
#define LCD_STRIP_BYTES (LCD_WIDTH * LCD_STRIP_ROWS * 2)
#define LCD_WRITE_HZ 4000000
#define LCD_FRAME_PERIOD_MS 1000

static const char *const TAG = "lcd_color_test";

static esp_err_t fill_screen(esp_lcd_panel_io_handle_t io, esp_lcd_panel_handle_t panel,
                             uint8_t *strip, uint16_t rgb565)
{
    // Send the most significant RGB565 byte first on the 8-bit data bus.
    for (size_t i = 0; i < LCD_STRIP_BYTES; i += 2) {
        strip[i] = (uint8_t)(rgb565 >> 8);
        strip[i + 1] = (uint8_t)rgb565;
    }

    for (int y = 0; y < LCD_HEIGHT; y += LCD_STRIP_ROWS) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(panel, 0, y, LCD_WIDTH, y + LCD_STRIP_ROWS, strip),
                            TAG, "write LCD rows starting at %d", y);
    }
    // A synchronous command waits for the final queued color transfer before strip is reused.
    return esp_lcd_panel_io_tx_param(io, LCD_CMD_NOP, NULL, 0);
}

void lcd_run_color_test(void)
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
    static const struct {
        const char *name;
        uint16_t rgb565;
    } colors[] = {
        {"red", 0xf800},
        {"green", 0x07e0},
        {"blue", 0x001f},
    };

    esp_err_t ret;
    esp_lcd_i80_bus_handle_t bus = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_handle_t panel = NULL;
    uint8_t *strip = NULL;
    ESP_GOTO_ON_ERROR(esp_lcd_new_i80_bus(&bus_config, &bus), done, TAG, "create i80 bus");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_io_i80(bus, &io_config, &io), done, TAG, "create LCD I/O");
    ESP_GOTO_ON_ERROR(esp_lcd_new_panel_st7789(io, &panel_config, &panel), done, TAG, "create ST7789 panel");
    strip = esp_lcd_i80_alloc_draw_buffer(io, LCD_STRIP_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    ESP_GOTO_ON_FALSE(strip, ESP_ERR_NO_MEM, done, TAG, "allocate LCD strip");

    ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(panel), done, TAG, "reset panel");
    // Sleep out must follow a software reset by at least 120 ms.
    vTaskDelay(pdMS_TO_TICKS(150) + 1);
    ESP_GOTO_ON_ERROR(esp_lcd_panel_init(panel), done, TAG, "initialize panel");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_set_gap(panel, LCD_X_OFFSET, LCD_Y_OFFSET), done, TAG, "set panel offsets");
    ESP_GOTO_ON_ERROR(esp_lcd_panel_invert_color(panel, LCD_INVERT_COLORS), done, TAG, "set panel inversion");

    ESP_LOGD(TAG, "ST7789 %dx%d on 8-bit i80, WR %u Hz", LCD_WIDTH, LCD_HEIGHT, (unsigned)LCD_WRITE_HZ);
    TickType_t next_frame = xTaskGetTickCount();
    size_t color = 0;
    bool display_on = false;
    while (true) {
        ESP_GOTO_ON_ERROR(fill_screen(io, panel, strip, colors[color].rgb565), done, TAG, "fill LCD frame");
        if (!display_on) {
            ESP_GOTO_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), done, TAG, "enable display after first frame");
            display_on = true;
        }
        ESP_LOGD(TAG, "frame sent: %s", colors[color].name);
        color = (color + 1) % (sizeof(colors) / sizeof(colors[0]));
        xTaskDelayUntil(&next_frame, pdMS_TO_TICKS(LCD_FRAME_PERIOD_MS));
    }

done:
    ESP_LOGE(TAG, "LCD test stopped: %s", esp_err_to_name(ret));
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
