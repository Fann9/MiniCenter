/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>

#include "esp_err.h"

typedef struct {
    bool on;
    bool automatic;
} status_led_state_t;

/* Configure the board's GPIO32 LED as an output and leave it off. */
esp_err_t status_led_init(void);
status_led_state_t status_led_get_state(void);
/* Save the manual setting without changing the current mode. */
esp_err_t status_led_set_manual(bool on);
/* Select manual mode and apply its new setting together. */
esp_err_t status_led_override_manual(bool on);
esp_err_t status_led_set_automatic(bool enabled);
void status_led_update_illuminance(double illuminance_lx, bool valid);
