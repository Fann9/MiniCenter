/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

#define AHT20_I2C_ADDRESS 0x38

typedef struct {
    float temperature_c;
    float relative_humidity_pct;
} aht20_sample_t;

/* Attach to an existing I2C bus. The caller owns the returned device handle. */
esp_err_t aht20_init(i2c_master_bus_handle_t bus, i2c_master_dev_handle_t *device);

/* Trigger one measurement and update sample only after checking status and CRC. */
esp_err_t aht20_read(i2c_master_dev_handle_t device, aht20_sample_t *sample);
