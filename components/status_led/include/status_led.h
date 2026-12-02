/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>

#include "esp_err.h"

/* Configure the board's GPIO32 LED as an output and leave it off. */
esp_err_t status_led_init(void);
esp_err_t status_led_set(bool on);
