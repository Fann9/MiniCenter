/* SPDX-License-Identifier: CC0-1.0 */

#include "bh1750.h"

#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BH1750_ADDR_LOW 0x23
#define BH1750_ADDR_HIGH 0x5C
#define BH1750_I2C_SPEED_HZ 100000
#define BH1750_I2C_TIMEOUT_MS 100
#define BH1750_CONTINUOUS_H_RESOLUTION 0x10
#define BH1750_FIRST_MEASUREMENT_MS 200

esp_err_t bh1750_init(i2c_master_bus_handle_t bus, i2c_master_dev_handle_t *device,
                     uint16_t *address)
{
    if (bus == NULL || device == NULL || address == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint16_t detected_address = BH1750_ADDR_LOW;
    esp_err_t err = i2c_master_probe(bus, detected_address, BH1750_I2C_TIMEOUT_MS);
    if (err == ESP_ERR_NOT_FOUND) {
        detected_address = BH1750_ADDR_HIGH;
        err = i2c_master_probe(bus, detected_address, BH1750_I2C_TIMEOUT_MS);
    }
    if (err != ESP_OK) {
        return err;
    }

    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = detected_address,
        .scl_speed_hz = BH1750_I2C_SPEED_HZ,
    };
    i2c_master_dev_handle_t sensor;
    err = i2c_master_bus_add_device(bus, &config, &sensor);
    if (err != ESP_OK) {
        return err;
    }

    const uint8_t opcode = BH1750_CONTINUOUS_H_RESOLUTION;
    err = i2c_master_transmit(sensor, &opcode, sizeof(opcode), BH1750_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(sensor);
        return err;
    }

    // ROHM specifies up to 180 ms for the first high-resolution sample.
    vTaskDelay(pdMS_TO_TICKS(BH1750_FIRST_MEASUREMENT_MS) + 1);
    *device = sensor;
    *address = detected_address;
    return ESP_OK;
}

esp_err_t bh1750_read(i2c_master_dev_handle_t device, double *illuminance_lx)
{
    if (device == NULL || illuminance_lx == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t data[2];
    esp_err_t err = i2c_master_receive(device, data, sizeof(data), BH1750_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }

    const uint16_t raw = ((uint16_t)data[0] << 8) | data[1];
    *illuminance_lx = raw / 1.2;
    return ESP_OK;
}
