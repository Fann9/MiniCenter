/* SPDX-License-Identifier: CC0-1.0 */

#include "board_buttons.h"

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "multi_button.h"

static const char *const TAG = "buttons";

static const struct {
    gpio_num_t gpio;
    const char *name;
} board_keys[] = {
    [BOARD_BUTTON_SW2] = {GPIO_NUM_0, "SW2"},
    [BOARD_BUTTON_SW3] = {GPIO_NUM_34, "SW3"},
};

#define BUTTON_COUNT (sizeof(board_keys) / sizeof(board_keys[0]))
#define HOLD_REPEAT_US 200000

static Button buttons[BUTTON_COUNT];
static int64_t next_hold_time[BUTTON_COUNT];
static esp_timer_handle_t poll_timer;
static board_button_event_cb_t event_callback;

static uint8_t read_button(uint8_t id)
{
    return (uint8_t)gpio_get_level(board_keys[id].gpio);
}

static void report_event(Button *button, void *user_data)
{
    static const char *const names[BTN_EVENT_COUNT] = {
        [BTN_SINGLE_CLICK] = "single_click",
        [BTN_DOUBLE_CLICK] = "double_click",
        [BTN_LONG_PRESS_START] = "long_press",
    };
    const uint8_t id = button->button_id;
    const ButtonEvent event = button_get_event(button);
    if (event != BTN_LONG_PRESS_HOLD) {
        ESP_LOGI(TAG, "%s GPIO%d %s", board_keys[id].name, board_keys[id].gpio, names[event]);
    }
    if (!event_callback) {
        return;
    }
    if (event == BTN_LONG_PRESS_START || event == BTN_LONG_PRESS_HOLD) {
        const int64_t now = esp_timer_get_time();
        const bool started = event == BTN_LONG_PRESS_START;
        if (started || now >= next_hold_time[id]) {
            next_hold_time[id] = now + HOLD_REPEAT_US;
            event_callback((board_button_t)id, started ? BOARD_BUTTON_LONG_PRESS : BOARD_BUTTON_HOLD);
        }
    } else {
        const board_button_event_t click = event == BTN_SINGLE_CLICK ? BOARD_BUTTON_SINGLE_CLICK :
                                                                       BOARD_BUTTON_DOUBLE_CLICK;
        event_callback((board_button_t)id, click);
    }
}

static void button_task(void *arg)
{
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    for (uint8_t id = 0; id < BUTTON_COUNT; ++id) {
        Button *button = &buttons[id];
        button_init(button, read_button, 0, id);
        button_attach(button, BTN_SINGLE_CLICK, report_event, NULL);
        button_attach(button, BTN_DOUBLE_CLICK, report_event, NULL);
        button_attach(button, BTN_LONG_PRESS_START, report_event, NULL);
        button_attach(button, BTN_LONG_PRESS_HOLD, report_event, NULL);
        button_start(button);
    }

    while (true) {
        button_ticks();
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

static void notify_button_task(void *arg)
{
    xTaskNotifyGive((TaskHandle_t)arg);
}

esp_err_t board_buttons_start(board_button_event_cb_t on_event)
{
    ESP_RETURN_ON_FALSE(poll_timer == NULL, ESP_ERR_INVALID_STATE, TAG, "buttons already started");

    // Both switches have external pull-ups. GPIO0 also serves the auto-download circuit.
    const gpio_config_t config = {
        .pin_bit_mask = (1ULL << GPIO_NUM_0) | (1ULL << GPIO_NUM_34),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&config), TAG, "configure button inputs");

    event_callback = on_event;
    TaskHandle_t task;
    ESP_RETURN_ON_FALSE(xTaskCreate(button_task, "buttons", 3072, NULL, 5, &task) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "create button task");

    const esp_timer_create_args_t timer_config = {
        .callback = notify_button_task,
        .arg = task,
        .name = "button_poll",
        .skip_unhandled_events = true,
    };
    esp_err_t err = esp_timer_create(&timer_config, &poll_timer);
    if (err == ESP_OK) {
        err = esp_timer_start_periodic(poll_timer, TICKS_INTERVAL * 1000ULL);
        if (err != ESP_OK) {
            esp_timer_delete(poll_timer);
            poll_timer = NULL;
        }
    }
    if (err != ESP_OK) {
        vTaskDelete(task);
    }
    return err;
}
