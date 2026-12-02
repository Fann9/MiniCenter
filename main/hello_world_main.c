/* SPDX-License-Identifier: CC0-1.0 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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
#define SENSOR_I2C_CLOCK_HZ 100000
#define SENSOR_I2C_TIMEOUT_MS 100
#define BH1750_ADDR_LOW 0x23
#define BH1750_ADDR_HIGH 0x5C
#define BH1750_CONTINUOUS_H_RESOLUTION 0x10
#define BH1750_FIRST_MEASUREMENT_MS 200
#define BH1750_SAMPLE_PERIOD_MS 1000

static const char *const TAG = "bh1750_test";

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

static void bh1750_test(void)
{
    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = SENSOR_I2C_SDA,
        .scl_io_num = SENSOR_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &bus));

    uint16_t address = BH1750_ADDR_LOW;
    esp_err_t err = i2c_master_probe(bus, address, SENSOR_I2C_TIMEOUT_MS);
    if (err == ESP_ERR_NOT_FOUND) {
        address = BH1750_ADDR_HIGH;
        err = i2c_master_probe(bus, address, SENSOR_I2C_TIMEOUT_MS);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BH1750 probe failed (0x23 / 0x5C): %s", esp_err_to_name(err));
        ESP_ERROR_CHECK(i2c_del_master_bus(bus));
        return;
    }

    const i2c_device_config_t device_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = SENSOR_I2C_CLOCK_HZ,
    };
    i2c_master_dev_handle_t device;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &device_config, &device));

    const uint8_t opcode = BH1750_CONTINUOUS_H_RESOLUTION;
    err = i2c_master_transmit(device, &opcode, sizeof(opcode), SENSOR_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BH1750 measurement setup failed at 0x%02X: %s",
                 (unsigned int)address, esp_err_to_name(err));
        ESP_ERROR_CHECK(i2c_master_bus_rm_device(device));
        ESP_ERROR_CHECK(i2c_del_master_bus(bus));
        return;
    }

    ESP_LOGI(TAG, "BH1750 ready at 0x%02X (SDA GPIO%d, SCL GPIO%d)",
             (unsigned int)address, SENSOR_I2C_SDA, SENSOR_I2C_SCL);
    // ROHM specifies up to 180 ms for the first high-resolution sample.
    vTaskDelay(pdMS_TO_TICKS(BH1750_FIRST_MEASUREMENT_MS));

    TickType_t last_sample = xTaskGetTickCount();
    while (true) {
        uint8_t data[2];
        err = i2c_master_receive(device, data, sizeof(data), SENSOR_I2C_TIMEOUT_MS);
        if (err == ESP_OK) {
            const uint16_t raw = ((uint16_t)data[0] << 8) | data[1];
            ESP_LOGI(TAG, "Illuminance: %.2f lx", raw / 1.2);
        } else {
            ESP_LOGW(TAG, "BH1750 read failed: %s", esp_err_to_name(err));
        }
        xTaskDelayUntil(&last_sample, pdMS_TO_TICKS(BH1750_SAMPLE_PERIOD_MS));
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

    BaseType_t echo_task_result = xTaskCreate(uart_echo_task, "uart_echo", 3072,
                                            NULL, 5, NULL);
    ESP_ERROR_CHECK(echo_task_result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    bh1750_test();
}
