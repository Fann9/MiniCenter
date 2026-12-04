/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "esp_err.h"

typedef enum {
    BOARD_BUTTON_SW2,  // GPIO0
    BOARD_BUTTON_SW3,  // GPIO34
} board_button_t;

typedef void (*board_button_click_cb_t)(board_button_t button);

esp_err_t board_buttons_start(board_button_click_cb_t on_click);
