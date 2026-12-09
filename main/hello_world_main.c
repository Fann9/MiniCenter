/* SPDX-License-Identifier: CC0-1.0 */

#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "aht20.h"
#include "bh1750.h"
#include "board_buttons.h"
#include "bt_speaker.h"
#include "driver/i2c_master.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iis_voice.h"
#include "lcd_lyrics.h"
#include "sdkconfig.h"
#include "status_led.h"
#include "wifi_clock.h"

#define UART_PORT UART_NUM_0
#define UART_BAUD_RATE 115200
#define UART_RX_BUFFER_SIZE 2048
#define UART_TX_BUFFER_SIZE 2048
#define UART_RX_WAIT_MS 20
#define LINE_BUFFER_SIZE 1024

#define SENSOR_I2C_SDA GPIO_NUM_21
#define SENSOR_I2C_SCL GPIO_NUM_22
#define SENSOR_SAMPLE_RATE_HZ 3

typedef struct {
    uint32_t sequence;
    esp_err_t bus_status;
    esp_err_t aht20_init_status;
    esp_err_t bh1750_init_status;
    esp_err_t aht20_read_status;
    esp_err_t bh1750_read_status;
    uint16_t bh1750_address;
    aht20_sample_t aht20;
    double illuminance_lx;
} sensor_sample_t;

static sensor_sample_t latest_sample;
static portMUX_TYPE sample_lock = portMUX_INITIALIZER_UNLOCKED;

static void publish_sample(sensor_sample_t *sample)
{
    ++sample->sequence;
    taskENTER_CRITICAL(&sample_lock);
    latest_sample = *sample;
    taskEXIT_CRITICAL(&sample_lock);
    const bool aht20_valid = sample->bus_status == ESP_OK && sample->aht20_init_status == ESP_OK &&
                             sample->aht20_read_status == ESP_OK;
    lcd_lyrics_set_environment(aht20_valid, (int)lroundf(sample->aht20.temperature_c),
                              (int)lroundf(sample->aht20.relative_humidity_pct));
}

static sensor_sample_t copy_latest_sample(void)
{
    taskENTER_CRITICAL(&sample_lock);
    const sensor_sample_t sample = latest_sample;
    taskEXIT_CRITICAL(&sample_lock);
    return sample;
}

static bool sample_is_complete(const sensor_sample_t *sample)
{
    return sample->sequence != 0 && sample->bus_status == ESP_OK &&
           sample->aht20_init_status == ESP_OK && sample->aht20_read_status == ESP_OK &&
           sample->bh1750_init_status == ESP_OK && sample->bh1750_read_status == ESP_OK;
}

static void __attribute__((format(printf, 1, 2))) uart_sendf(const char *format, ...)
{
    char message[160];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    if (length > 0 && (size_t)length < sizeof(message)) {
        uart_write_bytes(UART_PORT, message, (size_t)length);
    }
}

static void uart_report_setup(const sensor_sample_t *sample)
{
    if (sample->bus_status != ESP_OK) {
        uart_sendf("I2C bus setup failed (%s)\r\n", esp_err_to_name(sample->bus_status));
        return;
    }

    if (sample->aht20_init_status == ESP_OK) {
        uart_sendf("AHT20 ready at 0x%02X (SDA GPIO%d, SCL GPIO%d)\r\n",
                   (unsigned int)AHT20_I2C_ADDRESS, SENSOR_I2C_SDA, SENSOR_I2C_SCL);
    } else {
        uart_sendf("AHT20 setup failed (%s)\r\n", esp_err_to_name(sample->aht20_init_status));
    }

    if (sample->bh1750_init_status == ESP_OK) {
        uart_sendf("BH1750 ready at 0x%02X (SDA GPIO%d, SCL GPIO%d)\r\n",
                   (unsigned int)sample->bh1750_address, SENSOR_I2C_SDA, SENSOR_I2C_SCL);
    } else {
        uart_sendf("BH1750 setup failed (%s)\r\n", esp_err_to_name(sample->bh1750_init_status));
    }
}

static void uart_report_readings(const sensor_sample_t *sample)
{
    if (sample->bus_status != ESP_OK) {
        return;
    }

    if (sample_is_complete(sample)) {
#ifdef CONFIG_MINICENTER_UART_SENSOR_OUTPUT
        uart_sendf("sensors:%.2f,%.2f,%.2f\r\n", sample->aht20.temperature_c,
                   sample->aht20.relative_humidity_pct, sample->illuminance_lx);
#endif
        return;
    }

    if (sample->aht20_init_status == ESP_OK && sample->aht20_read_status != ESP_OK) {
        uart_sendf("AHT20 read failed (%s)\r\n", esp_err_to_name(sample->aht20_read_status));
    }
    if (sample->bh1750_init_status == ESP_OK && sample->bh1750_read_status != ESP_OK) {
        uart_sendf("BH1750 read failed (%s)\r\n", esp_err_to_name(sample->bh1750_read_status));
    }
}

static void request_sensor_announcement(void)
{
    const sensor_sample_t sample = copy_latest_sample();
    const bool bus_ready = sample.sequence != 0 && sample.bus_status == ESP_OK;
    const iis_voice_sample_t announcement = {
        .temperature_c = sample.aht20.temperature_c,
        .humidity_pct = sample.aht20.relative_humidity_pct,
        .illuminance_lx = sample.illuminance_lx,
        .aht20_valid = bus_ready && sample.aht20_init_status == ESP_OK && sample.aht20_read_status == ESP_OK,
        .bh1750_valid = bus_ready && sample.bh1750_init_status == ESP_OK && sample.bh1750_read_status == ESP_OK,
    };
    const esp_err_t err = iis_voice_request(&announcement);
    switch (err) {
    case ESP_OK:
        uart_sendf("Voice announcement queued\r\n");
        break;
    case ESP_ERR_NOT_FOUND:
        uart_sendf("No valid sensor readings to announce\r\n");
        break;
    case ESP_ERR_TIMEOUT:
        uart_sendf("Voice queue full\r\n");
        break;
    default:
        uart_sendf("Voice unavailable (%s)\r\n", esp_err_to_name(err));
        break;
    }
}

static bool handle_serial_command(const uint8_t *line, size_t length)
{
    if (length >= 4 && memcmp(line, "time", 4) == 0 && (length == 4 || line[4] == ' ')) {
        if (length == 10 && line[7] == ':' && line[5] >= '0' && line[5] <= '2' &&
                line[6] >= '0' && line[6] <= '9' && line[8] >= '0' && line[8] <= '5' &&
                line[9] >= '0' && line[9] <= '9') {
            const unsigned hours = (line[5] - '0') * 10 + line[6] - '0';
            const unsigned minutes = (line[8] - '0') * 10 + line[9] - '0';
            if (hours < 24) {
                lcd_lyrics_set_clock(hours * 60 + minutes);
                uart_sendf("LCD time set to %02u:%02u\r\n", hours, minutes);
                return true;
            }
        }
        uart_sendf("Usage: time HH:MM\r\n");
        return true;
    }

    static const char metadata_command[] = "bt metadata";
    if (length == sizeof(metadata_command) - 1 && memcmp(line, metadata_command, length) == 0) {
        const bt_speaker_playback_t player = bt_speaker_get_playback();
        uart_sendf("LCD track: %s | artist: %s\r\n", player.title[0] ? player.title : "--",
                   player.artist[0] ? player.artist : "--");
        const esp_err_t err = bt_speaker_request_metadata();
        if (err != ESP_OK) {
            uart_sendf("Track metadata unavailable (%s)\r\n", esp_err_to_name(err));
        }
        return true;
    }

    static const char audio_status_command[] = "bt status";
    if (length == sizeof(audio_status_command) - 1 && memcmp(line, audio_status_command, length) == 0) {
        const iis_bt_audio_status_t status = iis_audio_get_bt_status();
        uart_sendf("BT audio: %u Hz, %u ch, volume %d%%; PCM %u bytes, I2S %u frames, %u dropped\r\n",
                   status.sample_rate, status.channels, iis_audio_get_volume(), status.pcm_bytes,
                   status.frames_written, status.packets_dropped);
        return true;
    }

    static const char volume_command[] = "volume";
    const size_t volume_length = sizeof(volume_command) - 1;
    if (length >= volume_length && memcmp(line, volume_command, volume_length) == 0 &&
        (length == volume_length || line[volume_length] == ' ')) {
        const size_t value_start = volume_length + 1;
        const int previous = iis_audio_get_volume();
        int percent = 0;
        size_t i = value_start;
        for (; i < length; ++i) {
            const int digit = line[i] - '0';
            if (digit < 0 || digit > 9 || percent > 100) {
                break;
            }
            percent = percent * 10 + digit;
        }
        if (length <= value_start || i != length || iis_audio_set_volume(percent) != ESP_OK) {
            uart_sendf("Usage: volume <0-100>\r\n");
        } else {
            if (percent != previous) {
                bt_speaker_notify_volume_changed();
            }
            uart_sendf("Volume set to %d%%\r\n", percent);
        }
        return true;
    }

    static const char speak_command[] = "speak";
    if (length == sizeof(speak_command) - 1 && memcmp(line, speak_command, length) == 0) {
        request_sensor_announcement();
        return true;
    }

    return false;
}

static void uart_task(void *arg)
{
    uint8_t line[LINE_BUFFER_SIZE];
    size_t line_length = 0;
    bool previous_was_cr = false;
    uint8_t received[64];
    uint32_t last_sequence = 0;
    bool report_setup = true;

    while (true) {
        const sensor_sample_t sample = copy_latest_sample();
        if (sample.sequence != last_sequence) {
            if (report_setup) {
                uart_report_setup(&sample);
                report_setup = false;
            }
            uart_report_readings(&sample);
            last_sequence = sample.sequence;
        }

        int count = uart_read_bytes(UART_PORT, received, sizeof(received),
                                    pdMS_TO_TICKS(UART_RX_WAIT_MS) + 1);
        for (int i = 0; i < count; ++i) {
            uint8_t ch = received[i];

            if (ch == '\n' && previous_was_cr) {
                previous_was_cr = false;
                continue;
            }
            previous_was_cr = (ch == '\r');

            if (ch == '\r' || ch == '\n') {
                if (handle_serial_command(line, line_length)) {
                    line_length = 0;
                    continue;
                }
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

static void sensor_task(void *arg)
{
    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = SENSOR_I2C_SDA,
        .scl_io_num = SENSOR_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
    };
    sensor_sample_t sample = {0};
    i2c_master_bus_handle_t bus;
    sample.bus_status = i2c_new_master_bus(&bus_config, &bus);
    if (sample.bus_status != ESP_OK) {
        publish_sample(&sample);
        vTaskDelete(NULL);
        return;
    }

    i2c_master_dev_handle_t aht20 = NULL;
    i2c_master_dev_handle_t bh1750 = NULL;
    sample.aht20_init_status = aht20_init(bus, &aht20);
    sample.bh1750_init_status = bh1750_init(bus, &bh1750, &sample.bh1750_address);
    if (sample.aht20_init_status != ESP_OK && sample.bh1750_init_status != ESP_OK) {
        i2c_del_master_bus(bus);
        publish_sample(&sample);
        vTaskDelete(NULL);
        return;
    }

    TickType_t sample_time = xTaskGetTickCount();
    TickType_t remainder = 0;
    unsigned sensor_cycle = 0;
    while (true) {
        if (sensor_cycle == 0 && sample.aht20_init_status == ESP_OK) {
            sample.aht20_read_status = aht20_read(aht20, &sample.aht20);
        }
        if (sample.bh1750_init_status == ESP_OK) {
            sample.bh1750_read_status = bh1750_read(bh1750, &sample.illuminance_lx);
        }
        publish_sample(&sample);
        sensor_cycle = (sensor_cycle + 1) % SENSOR_SAMPLE_RATE_HZ;

        // Carry fractional ticks so three sampling periods add up to one second.
        TickType_t period = configTICK_RATE_HZ / SENSOR_SAMPLE_RATE_HZ;
        remainder += configTICK_RATE_HZ % SENSOR_SAMPLE_RATE_HZ;
        if (remainder >= SENSOR_SAMPLE_RATE_HZ) {
            ++period;
            remainder -= SENSOR_SAMPLE_RATE_HZ;
        }
        if (xTaskDelayUntil(&sample_time, period) == pdFALSE) {
            sample_time = xTaskGetTickCount();
        }
    }
}

static void handle_audio_button(board_button_t button, board_button_event_t event)
{
    if (event == BOARD_BUTTON_LONG_PRESS || event == BOARD_BUTTON_HOLD) {
        const int previous = iis_audio_get_volume();
        iis_audio_step_volume(button == BOARD_BUTTON_SW2);
        if (iis_audio_get_volume() != previous) {
            bt_speaker_notify_volume_changed();
        }
        lcd_lyrics_request_volume();
        return;
    }

    const bool previous = button == BOARD_BUTTON_SW2;
    const bool toggle = event == BOARD_BUTTON_DOUBLE_CLICK;
    const bt_speaker_control_t control = toggle ? BT_SPEAKER_TOGGLE_PLAYBACK :
                                        previous ? BT_SPEAKER_PREVIOUS_TRACK : BT_SPEAKER_NEXT_TRACK;
    const esp_err_t result = bt_speaker_send_control(control);
    if (result != ESP_OK) {
        uart_sendf("Bluetooth media control failed (%s)\r\n", esp_err_to_name(result));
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

    ESP_ERROR_CHECK(uart_driver_install(UART_PORT, UART_RX_BUFFER_SIZE, UART_TX_BUFFER_SIZE,
                                        0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_PORT, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(UART_PORT, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));

    ESP_ERROR_CHECK(status_led_init());
    const esp_err_t audio_status = iis_voice_start();
    if (audio_status == ESP_OK) {
        const esp_err_t bluetooth_status = bt_speaker_start();
        if (bluetooth_status != ESP_OK) {
            uart_sendf("Bluetooth speaker startup failed (%s)\r\n", esp_err_to_name(bluetooth_status));
        }
    } else {
        uart_sendf("Audio startup failed (%s)\r\n", esp_err_to_name(audio_status));
    }
    BaseType_t uart_task_result = xTaskCreate(uart_task, "serial", 4096, NULL, 5, NULL);
    ESP_ERROR_CHECK(uart_task_result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    BaseType_t sensor_task_result = xTaskCreate(sensor_task, "sensors", 4096, NULL, 6, NULL);
    ESP_ERROR_CHECK(sensor_task_result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

    esp_err_t button_status = board_buttons_start(handle_audio_button);
    if (button_status != ESP_OK) {
        uart_sendf("Button startup failed (%s)\r\n", esp_err_to_name(button_status));
    }
    if (xTaskCreatePinnedToCore(lcd_lyrics_task, "lyrics_lcd", 8192, NULL, 4, NULL, 1) != pdPASS) {
        uart_sendf("Lyrics display task startup failed\r\n");
    }
    if (xTaskCreate(wifi_clock_task, "wifi_clock", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        uart_sendf("Wi-Fi clock task startup failed\r\n");
    }
}
