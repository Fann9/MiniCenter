/* SPDX-License-Identifier: CC0-1.0 */

#include "status_led.h"

#include <math.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define STATUS_LED_GPIO GPIO_NUM_32
#define AUTO_LIGHT_THRESHOLD_LX 20.0

static const char *const TAG = "status_led";
static SemaphoreHandle_t light_lock;
static status_led_state_t light_state;
static bool manual_on;
static bool illuminance_valid;
static double latest_illuminance_lx;

esp_err_t status_led_init(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << STATUS_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    // Set the active-low LED's off level before enabling the output.
    esp_err_t err = gpio_set_level(STATUS_LED_GPIO, 1);
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_config(&config);
    if (err != ESP_OK) {
        return err;
    }
    light_lock = xSemaphoreCreateMutex();
    return light_lock ? ESP_OK : ESP_ERR_NO_MEM;
}

/* The existing automatic mode only turns the lamp on when the room is dark. */
static esp_err_t apply_light_state(void)
{
    if (light_state.automatic && (!illuminance_valid || latest_illuminance_lx >= AUTO_LIGHT_THRESHOLD_LX)) {
        return ESP_OK;
    }
    const bool on = light_state.automatic || manual_on;
    if (on == light_state.on) {
        return ESP_OK;
    }
    const esp_err_t err = gpio_set_level(STATUS_LED_GPIO, on ? 0 : 1);
    if (err == ESP_OK) {
        light_state.on = on;
        ESP_LOGI(TAG, "Bedroom LED %s", on ? "on" : "off");
    } else {
        ESP_LOGW(TAG, "Set bedroom LED: %s", esp_err_to_name(err));
    }
    return err;
}

status_led_state_t status_led_get_state(void)
{
    xSemaphoreTake(light_lock, portMAX_DELAY);
    const status_led_state_t state = light_state;
    xSemaphoreGive(light_lock);
    return state;
}

static esp_err_t set_manual(bool on, bool override_automatic)
{
    xSemaphoreTake(light_lock, portMAX_DELAY);
    manual_on = on;
    if (override_automatic) {
        light_state.automatic = false;
    }
    const esp_err_t err = apply_light_state();
    xSemaphoreGive(light_lock);
    return err;
}

esp_err_t status_led_set_manual(bool on)
{
    return set_manual(on, false);
}

esp_err_t status_led_override_manual(bool on)
{
    return set_manual(on, true);
}

esp_err_t status_led_set_automatic(bool enabled)
{
    xSemaphoreTake(light_lock, portMAX_DELAY);
    light_state.automatic = enabled;
    const esp_err_t err = apply_light_state();
    xSemaphoreGive(light_lock);
    return err;
}

void status_led_update_illuminance(double illuminance_lx, bool valid)
{
    xSemaphoreTake(light_lock, portMAX_DELAY);
    illuminance_valid = valid && isfinite(illuminance_lx);
    latest_illuminance_lx = illuminance_lx;
    if (light_state.automatic) {
        apply_light_state();
    }
    xSemaphoreGive(light_lock);
}
