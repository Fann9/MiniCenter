/* SPDX-License-Identifier: CC0-1.0 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "aht20.h"
#include "driver/i2c_master.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define UART_PORT UART_NUM_0
#define UART_BAUD_RATE 115200
#define UART_RX_BUFFER_SIZE 2048
#define LINE_BUFFER_SIZE 1024
#define SENSOR_I2C_SDA GPIO_NUM_21
#define SENSOR_I2C_SCL GPIO_NUM_22
#define AHT20_SAMPLE_PERIOD_MS 2000

static const char *const AHT20_TEST_TAG = "aht20_test";

static void uart_echo_task(void *arg)
{
    uint8_t line[LINE_BUFFER_SIZE];
    size_t line_length = 0;
    bool previous_was_cr = false;
    uint8_t received[64];

    while (true) {
        int count = uart_read_bytes(UART_PORT, received, sizeof(received),
                                    pdMS_TO_TICKS(100));
        for (int i = 0; i < count; ++i) {
            uint8_t ch = received[i];

            if (ch == '\n' && previous_was_cr) {
                previous_was_cr = false;
                continue;
            }
            previous_was_cr = (ch == '\r');

            if (ch == '\r' || ch == '\n') {
                if (line_length > 0) {
                    int written = uart_write_bytes(UART_PORT, line, line_length);
                    configASSERT(written == (int)line_length);
                }
                int newline_written = uart_write_bytes(UART_PORT, "\r\n", 2);
                configASSERT(newline_written == 2);
                line_length = 0;
                continue;
            }

            if (line_length < sizeof(line)) {
                line[line_length++] = ch;
            }
        }
    }
}

static void run_aht20_test(void)
{
    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = SENSOR_I2C_SDA,
        .scl_io_num = SENSOR_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        // The board has external 4.7 kOhm pull-ups on SDA and SCL.
        .flags.enable_internal_pullup = false,
    };
    i2c_master_bus_handle_t bus;
    esp_err_t err = i2c_new_master_bus(&bus_config, &bus);
    if (err != ESP_OK) {
        ESP_LOGE(AHT20_TEST_TAG, "I2C bus setup failed: %s", esp_err_to_name(err));
        return;
    }

    i2c_master_dev_handle_t device;
    err = aht20_init(bus, &device);
    if (err != ESP_OK) {
        ESP_LOGE(AHT20_TEST_TAG, "AHT20 setup at 0x%02X failed: %s", AHT20_I2C_ADDRESS, esp_err_to_name(err));
        i2c_del_master_bus(bus);
        return;
    }

    ESP_LOGI(AHT20_TEST_TAG, "AHT20 ready at 0x%02X (SDA GPIO%d, SCL GPIO%d)",
             AHT20_I2C_ADDRESS, SENSOR_I2C_SDA, SENSOR_I2C_SCL);
    TickType_t next_sample = xTaskGetTickCount();
    while (true) {
        aht20_sample_t sample;
        err = aht20_read(device, &sample);
        if (err == ESP_OK) {
            ESP_LOGI(AHT20_TEST_TAG, "Temperature: %.2f C, humidity: %.2f %%RH",
                     sample.temperature_c, sample.relative_humidity_pct);
        } else {
            ESP_LOGW(AHT20_TEST_TAG, "Measurement failed: %s", esp_err_to_name(err));
        }
        xTaskDelayUntil(&next_sample, pdMS_TO_TICKS(AHT20_SAMPLE_PERIOD_MS));
    }
}

void app_main(void)
{
    const uart_config_t uart_config = {
        .baud_rate = UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_ERROR_CHECK(uart_driver_install(UART_PORT, UART_RX_BUFFER_SIZE, 0,
                                        0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_PORT, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(UART_PORT, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));

    configASSERT(xTaskCreate(uart_echo_task, "uart_echo", 3072, NULL, 5,
                             NULL) == pdPASS);
    run_aht20_test();
}
