/* SPDX-License-Identifier: CC0-1.0 */

#include "motor.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MOTOR_IN1 GPIO_NUM_16
#define MOTOR_IN2 GPIO_NUM_17
#define MOTOR_DRIVE_US 1000000
#define MOTOR_COAST_US 100000

enum {
    COMMAND_FORWARD = 1 << 0,
    COMMAND_REVERSE = 1 << 1,
    COMMAND_STOP = 1 << 2,
};

static const char *const TAG = "motor";
static TaskHandle_t driver_task;
static atomic_int output_state = MOTOR_UNAVAILABLE;
static atomic_bool pulse_ready;

static esp_err_t coast(void)
{
    // In PWM mode both low inputs put the DRV8212 outputs in high impedance.
    const esp_err_t in1 = gpio_set_level(MOTOR_IN1, 0);
    const esp_err_t in2 = gpio_set_level(MOTOR_IN2, 0);
    return in1 == ESP_OK ? in2 : in1;
}

static void wait_for_interval(int64_t duration_us, bool cancel_on_stop)
{
    const int64_t deadline = esp_timer_get_time() + duration_us;
    for (int64_t remaining = duration_us; remaining > 0; remaining = deadline - esp_timer_get_time()) {
        // Round up to a tick and recheck the deadline after any notification.
        const TickType_t ticks = (remaining * configTICK_RATE_HZ + 999999) / 1000000;
        uint32_t commands;
        if (xTaskNotifyWait(0, UINT32_MAX, &commands, ticks) == pdTRUE &&
            cancel_on_stop && (commands & COMMAND_STOP)) {
            return;
        }
    }
}

static void run_motor(void *arg)
{
    esp_err_t err;
    while (true) {
        uint32_t commands;
        if (xTaskNotifyWait(0, UINT32_MAX, &commands, portMAX_DELAY) != pdTRUE ||
            !(commands & (COMMAND_FORWARD | COMMAND_REVERSE))) {
            continue;
        }
        if (commands & COMMAND_STOP) {
            atomic_store(&pulse_ready, true);
            continue;
        }
        const bool forward = (commands & COMMAND_FORWARD) != 0;
        err = gpio_set_level(forward ? MOTOR_IN1 : MOTOR_IN2, 1);
        if (err != ESP_OK) {
            break;
        }
        atomic_store(&output_state, forward ? MOTOR_FORWARD : MOTOR_REVERSE);
        wait_for_interval(MOTOR_DRIVE_US, true);
        err = coast();
        if (err != ESP_OK) {
            break;
        }
        atomic_store(&output_state, MOTOR_STOPPED);
        wait_for_interval(MOTOR_COAST_US, false);
        atomic_store(&pulse_ready, true);
    }

    coast();
    atomic_store(&output_state, MOTOR_UNAVAILABLE);
    ESP_LOGE(TAG, "Motor driver unavailable: %s", esp_err_to_name(err));
    // Keep the notification target valid if a stop request is already in flight.
    vTaskSuspend(NULL);
}

esp_err_t motor_start(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = (1ULL << MOTOR_IN1) | (1ULL << MOTOR_IN2),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = coast();
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_config(&config);
    if (err != ESP_OK) {
        return err;
    }
    if (xTaskCreate(run_motor, "motor", 3072, NULL, 6, &driver_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    atomic_store(&output_state, MOTOR_STOPPED);
    atomic_store(&pulse_ready, true);
    return ESP_OK;
}

motor_state_t motor_get_state(void)
{
    return atomic_load(&output_state);
}

esp_err_t motor_request_pulse(motor_state_t direction)
{
    if (direction != MOTOR_FORWARD && direction != MOTOR_REVERSE) {
        return ESP_ERR_INVALID_ARG;
    }
    if (motor_get_state() == MOTOR_UNAVAILABLE) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!atomic_exchange(&pulse_ready, false)) {
        return ESP_ERR_TIMEOUT;
    }
    xTaskNotify(driver_task, direction == MOTOR_FORWARD ? COMMAND_FORWARD : COMMAND_REVERSE, eSetBits);
    return ESP_OK;
}

void motor_request_stop(void)
{
    if (motor_get_state() != MOTOR_UNAVAILABLE && !atomic_load(&pulse_ready)) {
        xTaskNotify(driver_task, COMMAND_STOP, eSetBits);
    }
}
