/* SPDX-License-Identifier: CC0-1.0 */

#include "status_led.h"

#include "driver/gpio.h"

#define STATUS_LED_GPIO GPIO_NUM_32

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
    return gpio_config(&config);
}

esp_err_t status_led_set(bool on)
{
    return gpio_set_level(STATUS_LED_GPIO, on ? 0 : 1);
}
