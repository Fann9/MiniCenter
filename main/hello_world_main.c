/* SPDX-License-Identifier: CC0-1.0 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iis_audio_test.h"

#define UART_PORT UART_NUM_0
#define UART_BAUD_RATE 115200
#define UART_RX_BUFFER_SIZE 2048
#define LINE_BUFFER_SIZE 1024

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
    iis_run_audio_test();
}
