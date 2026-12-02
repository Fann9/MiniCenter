/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

/* Start continuous measurements on an existing bus. The caller owns the device handle. */
esp_err_t bh1750_init(i2c_master_bus_handle_t bus, i2c_master_dev_handle_t *device,
                     uint16_t *address);

/* Read the latest measurement in lux. Update the output only on success. */
esp_err_t bh1750_read(i2c_master_dev_handle_t device, double *illuminance_lx);
