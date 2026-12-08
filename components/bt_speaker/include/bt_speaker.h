/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include "esp_err.h"

esp_err_t bt_speaker_start(void);
void bt_speaker_notify_volume_changed(void);
