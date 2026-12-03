/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "esp_err.h"

/* Connect MiniLight through the board's MX-02P and confirm it is the only active link. */
esp_err_t mx02p_connect_minilight(void);
