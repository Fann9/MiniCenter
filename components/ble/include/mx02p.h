/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>

#include "esp_err.h"

esp_err_t mx02p_start(void);
void mx02p_set_lamp(bool on);
bool mx02p_request_connection(void);
