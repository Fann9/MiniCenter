/* SPDX-License-Identifier: CC0-1.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#define HOUSE_MQTT_IP_SIZE 16

typedef struct {
    double temperature_c;
    double humidity_pct;
    double illuminance_lx;
} house_mqtt_sample_t;

typedef bool (*house_mqtt_read_sample_t)(house_mqtt_sample_t *sample);

esp_err_t house_mqtt_start(house_mqtt_read_sample_t read_sample);
void house_mqtt_update_illuminance(double illuminance_lx, bool valid);
esp_err_t house_mqtt_get_wifi_status(char *status, size_t size);
esp_err_t house_mqtt_get_broker_ip(char ip[HOUSE_MQTT_IP_SIZE]);
esp_err_t house_mqtt_set_broker_ip(const char *ip);
