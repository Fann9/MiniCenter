/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "esp_err.h"

typedef enum {
    MOTOR_UNAVAILABLE,
    MOTOR_STOPPED,
    MOTOR_FORWARD,
    MOTOR_REVERSE,
} motor_state_t;

esp_err_t motor_start(void);
motor_state_t motor_get_state(void);
/* A pulse request is accepted only while idle and past the coast interval. */
esp_err_t motor_request_pulse(motor_state_t direction);
void motor_request_stop(void);
