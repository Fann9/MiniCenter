/* SPDX-License-Identifier: CC0-1.0 */

#include "aht20.h"

#include <stddef.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define AHT20_I2C_SPEED_HZ 100000
#define AHT20_I2C_TIMEOUT_MS 50
#define AHT20_POWER_ON_DELAY_MS 100
#define AHT20_MEASUREMENT_DELAY_MS 80
#define AHT20_BUSY_POLL_INTERVAL_MS 10
#define AHT20_BUSY_POLL_ATTEMPTS 8
#define AHT20_STATUS_BUSY 0x80
#define AHT20_STATUS_CALIBRATED_AND_OTP_VALID 0x18

static uint8_t aht20_crc8(const uint8_t *data, size_t length)
{
    uint8_t crc = 0xff;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (uint8_t)((crc << 1) ^ ((crc & 0x80) ? 0x31 : 0));
        }
    }
    return crc;
}

esp_err_t aht20_init(i2c_master_bus_handle_t bus, i2c_master_dev_handle_t *device)
{
    if (bus == NULL || device == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    vTaskDelay(pdMS_TO_TICKS(AHT20_POWER_ON_DELAY_MS) + 1);
    esp_err_t err = i2c_master_probe(bus, AHT20_I2C_ADDRESS, AHT20_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }

    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AHT20_I2C_ADDRESS,
        .scl_speed_hz = AHT20_I2C_SPEED_HZ,
    };
    return i2c_master_bus_add_device(bus, &config, device);
}

esp_err_t aht20_read(i2c_master_dev_handle_t device, aht20_sample_t *sample)
{
    if (device == NULL || sample == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint8_t trigger[] = {0xac, 0x33, 0x00};
    esp_err_t err = i2c_master_transmit(device, trigger, sizeof(trigger), AHT20_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(AHT20_MEASUREMENT_DELAY_MS) + 1);

    /* AHT20 B5, Figure 18: 0x71 is the address byte for a read from 0x38. */
    uint8_t frame[7];
    for (unsigned attempt = 0; attempt < AHT20_BUSY_POLL_ATTEMPTS; ++attempt) {
        err = i2c_master_receive(device, frame, sizeof(frame), AHT20_I2C_TIMEOUT_MS);
        if (err != ESP_OK) {
            return err;
        }
        if ((frame[0] & AHT20_STATUS_BUSY) == 0) {
            break;
        }
        if (attempt + 1 == AHT20_BUSY_POLL_ATTEMPTS) {
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(AHT20_BUSY_POLL_INTERVAL_MS) + 1);
    }

    if (aht20_crc8(frame, sizeof(frame) - 1) != frame[6]) {
        return ESP_ERR_INVALID_CRC;
    }
    if ((frame[0] & AHT20_STATUS_CALIBRATED_AND_OTP_VALID) != AHT20_STATUS_CALIBRATED_AND_OTP_VALID) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint32_t raw_humidity = ((uint32_t)frame[1] << 12) |
                                  ((uint32_t)frame[2] << 4) | (frame[3] >> 4);
    const uint32_t raw_temperature = ((uint32_t)(frame[3] & 0x0f) << 16) |
                                     ((uint32_t)frame[4] << 8) | frame[5];
    sample->relative_humidity_pct = raw_humidity * (100.0f / 1048576.0f);
    sample->temperature_c = raw_temperature * (200.0f / 1048576.0f) - 50.0f;
    return ESP_OK;
}
