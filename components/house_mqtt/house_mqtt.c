/* SPDX-License-Identifier: CC0-1.0 */

#include "house_mqtt.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "mqtt_client.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "status_led.h"

#if __has_include("mqtt_local_config.h")
#include "mqtt_local_config.h"
#endif

#ifndef MINICENTER_WIFI_SSID
#define MINICENTER_WIFI_SSID ""
#endif
#ifndef MINICENTER_WIFI_PASSWORD
#define MINICENTER_WIFI_PASSWORD ""
#endif
#ifndef MINICENTER_MQTT_USERNAME
#define MINICENTER_MQTT_USERNAME ""
#endif
#ifndef MINICENTER_MQTT_PASSWORD
#define MINICENTER_MQTT_PASSWORD ""
#endif

#define HOUSE_NUMBER "01"
#define REQUEST_TOPIC "sm" HOUSE_NUMBER
#define RESPONSE_TOPIC "smr" HOUSE_NUMBER
#define DEFAULT_BROKER_IP "192.168.43.48"
#define MQTT_PORT 1883
#define WIFI_RETRY_SECONDS 5
#define MQTT_RETRY_MS 5000
#define MQTT_REPORT_INTERVAL_MS 1000
#define MQTT_QOS 2
#define REQUEST_MAX_BYTES 256
#define BED_AUTO_LIGHT_THRESHOLD_LX 20.0

ESP_EVENT_DEFINE_BASE(HOUSE_WIFI_RETRY_EVENT);
enum { HOUSE_WIFI_RETRY_CONNECT };

typedef enum {
    WIFI_NEEDS_SSID,
    WIFI_SETUP_FAILED,
    WIFI_CONNECTING,
    WIFI_WAITING_FOR_IPV4,
    WIFI_RETRY_PENDING,
    WIFI_ONLINE,
} wifi_connection_state_t;

static const char *const TAG = "house_mqtt";
static const char *const BROKER_IP_KEY = "broker_ip";
static house_mqtt_read_sample_t read_environment;
static nvs_handle_t settings;
static SemaphoreHandle_t broker_lock;
static char broker_ip[HOUSE_MQTT_IP_SIZE] = DEFAULT_BROKER_IP;
// Hold broker_lock when using or replacing the client outside its event handler.
static esp_mqtt_client_handle_t client;
static atomic_bool mqtt_connected;
static wifi_connection_state_t wifi_state;
static esp_ip4_addr_t wifi_ipv4;
static unsigned wifi_disconnect_reason;
static esp_timer_handle_t wifi_retry_timer;

static SemaphoreHandle_t light_lock;
static bool bed_auto_light;
static bool manual_light_on;
static bool light_on;
static bool illuminance_valid;
static double latest_illuminance_lx;

// MQTT events for a client run in order on its task. Disconnect discards partial data.
static char request[REQUEST_MAX_BYTES + 1];
static int request_received;
static int request_length;

static bool is_ipv4(const char *ip)
{
    struct in_addr address;
    char canonical[HOUSE_MQTT_IP_SIZE];
    return inet_pton(AF_INET, ip, &address) == 1 &&
           inet_ntop(AF_INET, &address, canonical, sizeof(canonical)) &&
           strcmp(ip, canonical) == 0;
}

static bool has_nested_values(const char *json, int length)
{
    bool quoted = false;
    bool container_seen = false;
    for (int i = 0; i < length; ++i) {
        if (quoted && json[i] == '\\') {
            ++i;
        } else if (json[i] == '"') {
            quoted = !quoted;
        } else if (!quoted && (json[i] == '{' || json[i] == '[')) {
            if (container_seen) {
                return true;
            }
            container_seen = true;
        }
    }
    return false;
}

static void send_environment(esp_mqtt_client_handle_t mqtt, bool periodic)
{
    house_mqtt_sample_t sample;
    char temperature[24] = "";
    char humidity[24] = "";
    char illumination[24] = "";
    if (read_environment(&sample) && isfinite(sample.temperature_c) &&
        isfinite(sample.humidity_pct) && isfinite(sample.illuminance_lx)) {
        snprintf(temperature, sizeof(temperature), "%.2f", sample.temperature_c);
        snprintf(humidity, sizeof(humidity), "%.2f", sample.humidity_pct);
        snprintf(illumination, sizeof(illumination), "%.2f", sample.illuminance_lx);
    } else if (periodic) {
        return;
    }

    xSemaphoreTake(light_lock, portMAX_DELAY);
    const bool auto_enabled = bed_auto_light;
    xSemaphoreGive(light_lock);

    char response[256];
    int length = snprintf(response, sizeof(response),
                          "{\"temperature\":\"%s\",\"humidity\":\"%s\",\"illumination\":\"%s\","
                          "\"pressure\":\"\",\"noise\":\"00\",\"concentration\":\"\","
                          "\"alarm\":\"false\",\"alarmType\":\"\",\"bedAutoLight\":\"%s\"}",
                          temperature, humidity, illumination, auto_enabled ? "on" : "off");
    if (length <= 0 || length >= sizeof(response)) {
        ESP_LOGW(TAG, "Could not format sensor response");
        return;
    }

    if (periodic) {
        // Live values use QoS 0 so they never accumulate in the MQTT outbox.
        esp_mqtt_client_publish(mqtt, RESPONSE_TOPIC, response, length, 0, 0);
    } else if (esp_mqtt_client_enqueue(mqtt, RESPONSE_TOPIC, response, length, MQTT_QOS, 0, false) < 0) {
        ESP_LOGW(TAG, "Could not queue sensor response");
    }
}

static void publish_environment_task(void *arg)
{
    TickType_t report_time = xTaskGetTickCount();
    while (true) {
        if (xTaskDelayUntil(&report_time, pdMS_TO_TICKS(MQTT_REPORT_INTERVAL_MS)) == pdFALSE) {
            // Skip missed intervals after a slow network write.
            report_time = xTaskGetTickCount();
            continue;
        }
        if (xSemaphoreTake(broker_lock, 0) == pdTRUE) {
            if (client && wifi_state == WIFI_ONLINE && atomic_load(&mqtt_connected)) {
                send_environment(client, true);
            }
            xSemaphoreGive(broker_lock);
        }
    }
}

static bool json_string_is(const cJSON *json, const char *key, const char *value)
{
    const cJSON *field = cJSON_GetObjectItemCaseSensitive(json, key);
    return cJSON_IsString(field) && strcmp(field->valuestring, value) == 0;
}

// Called under light_lock by the MQTT event handler and the sampling task.
static void apply_light_state(void)
{
    if (bed_auto_light && !illuminance_valid) {
        return;
    }
    const bool on = bed_auto_light ? latest_illuminance_lx < BED_AUTO_LIGHT_THRESHOLD_LX : manual_light_on;
    if (on == light_on) {
        return;
    }

    esp_err_t err = status_led_set(on);
    if (err == ESP_OK) {
        light_on = on;
        ESP_LOGI(TAG, "Bedroom LED %s", on ? "on" : "off");
    } else {
        ESP_LOGW(TAG, "Set bedroom LED: %s", esp_err_to_name(err));
    }
}

void house_mqtt_update_illuminance(double illuminance_lx, bool valid)
{
    if (!light_lock) {
        return;
    }
    xSemaphoreTake(light_lock, portMAX_DELAY);
    illuminance_valid = valid && isfinite(illuminance_lx);
    latest_illuminance_lx = illuminance_lx;
    if (bed_auto_light) {
        apply_light_state();
    }
    xSemaphoreGive(light_lock);
}

static void apply_bedroom_switch(esp_mqtt_client_handle_t mqtt, const cJSON *json)
{
    const bool on = json_string_is(json, "switch", "on");
    if (!on && !json_string_is(json, "switch", "off")) {
        return;
    }
    const bool auto_switch = json_string_is(json, "device", "低亮度自动开灯");
    if (!auto_switch && !json_string_is(json, "device", "卧室的灯")) {
        return;
    }

    xSemaphoreTake(light_lock, portMAX_DELAY);
    if (auto_switch) {
        bed_auto_light = on;
    } else {
        manual_light_on = on;
    }
    apply_light_state();
    xSemaphoreGive(light_lock);

    if (auto_switch) {
        send_environment(mqtt, false);
    }
}

static void handle_request(esp_mqtt_client_handle_t mqtt, int length)
{
    // App requests are flat objects. Bound parser stack use on invalid input as well.
    if (memchr(request, '\0', length) || has_nested_values(request, length)) {
        return;
    }
    request[length] = '\0';
    const char *end;
    cJSON *json = cJSON_ParseWithLengthOpts(request, (size_t)length + 1, &end, true);
    if (cJSON_IsObject(json) && json_string_is(json, "houseNumber", HOUSE_NUMBER)) {
        if (json_string_is(json, "commandType", "data")) {
            send_environment(mqtt, false);
        } else if (json_string_is(json, "commandType", "mode")) {
            apply_bedroom_switch(mqtt, json);
        }
    }
    cJSON_Delete(json);
}

static void receive_request(esp_mqtt_event_handle_t event)
{
    if (event->current_data_offset == 0) {
        request_received = 0;
        request_length = 0;
        if (event->topic_len != sizeof(REQUEST_TOPIC) - 1 ||
            memcmp(event->topic, REQUEST_TOPIC, sizeof(REQUEST_TOPIC) - 1) != 0 ||
            event->total_data_len <= 0 || event->total_data_len > REQUEST_MAX_BYTES ||
            event->retain) {
            return;
        }
        request_length = event->total_data_len;
    }

    if (!request_length || event->current_data_offset != request_received ||
        event->data_len <= 0 || event->data_len > request_length - request_received) {
        request_length = 0;
        return;
    }
    memcpy(request + request_received, event->data, event->data_len);
    request_received += event->data_len;
    if (request_received == request_length) {
        request_length = 0;
        handle_request(event->client, request_received);
    }
}

static void on_mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    switch (id) {
    case MQTT_EVENT_CONNECTED:
        atomic_store(&mqtt_connected, true);
        if (esp_mqtt_client_subscribe_single(event->client, REQUEST_TOPIC, MQTT_QOS) < 0) {
            ESP_LOGW(TAG, "Could not subscribe to " REQUEST_TOPIC);
        }
        break;
    case MQTT_EVENT_SUBSCRIBED:
        if (event->error_handle && event->error_handle->error_type == MQTT_ERROR_TYPE_SUBSCRIBE_FAILED) {
            ESP_LOGW(TAG, "Broker rejected subscription to " REQUEST_TOPIC);
        } else {
            ESP_LOGI(TAG, "MQTT ready on " REQUEST_TOPIC);
        }
        break;
    case MQTT_EVENT_DATA:
        receive_request(event);
        break;
    case MQTT_EVENT_DISCONNECTED:
        atomic_store(&mqtt_connected, false);
        request_length = 0;
        ESP_LOGW(TAG, "MQTT disconnected; automatic reconnect is enabled");
        break;
    case MQTT_EVENT_ERROR:
        if (event->error_handle && event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            ESP_LOGW(TAG, "Broker rejected connection (code %d)", event->error_handle->connect_return_code);
        } else {
            ESP_LOGW(TAG, "MQTT transport error");
        }
        break;
    default:
        break;
    }
}

static esp_err_t connect_broker(void)
{
    if (wifi_state != WIFI_ONLINE || client) {
        return ESP_OK;
    }

    const bool use_auth = MINICENTER_MQTT_USERNAME[0] != '\0';
    const esp_mqtt_client_config_t config = {
        .broker.address.hostname = broker_ip,
        .broker.address.transport = MQTT_TRANSPORT_OVER_TCP,
        .broker.address.port = MQTT_PORT,
        .credentials.username = use_auth ? MINICENTER_MQTT_USERNAME : NULL,
        .credentials.authentication.password = use_auth ? MINICENTER_MQTT_PASSWORD : NULL,
        .session.protocol_ver = MQTT_PROTOCOL_V_3_1_1,
        .session.keepalive = 20,
        .network.reconnect_timeout_ms = MQTT_RETRY_MS,
        .network.timeout_ms = 3000,
    };
    esp_mqtt_client_handle_t mqtt = esp_mqtt_client_init(&config);
    ESP_RETURN_ON_FALSE(mqtt, ESP_ERR_NO_MEM, TAG, "create MQTT client");

    esp_err_t err = esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, on_mqtt_event, NULL);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Connecting to MQTT broker %s:%d", broker_ip, MQTT_PORT);
        err = esp_mqtt_client_start(mqtt);
    }
    if (err == ESP_OK) {
        client = mqtt;
    } else {
        esp_mqtt_client_destroy(mqtt);
    }
    return err;
}

static void schedule_wifi_retry(void)
{
    esp_err_t err = esp_timer_start_once(wifi_retry_timer, WIFI_RETRY_SECONDS * 1000000ULL);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Could not schedule Wi-Fi retry (%s)", esp_err_to_name(err));
    }
}

static void post_wifi_retry(void *arg)
{
    if (esp_event_post(HOUSE_WIFI_RETRY_EVENT, HOUSE_WIFI_RETRY_CONNECT, NULL, 0, 0) != ESP_OK) {
        schedule_wifi_retry();
    }
}

static void connect_wifi(void)
{
    xSemaphoreTake(broker_lock, portMAX_DELAY);
    wifi_state = WIFI_CONNECTING;
    xSemaphoreGive(broker_lock);
    ESP_LOGI(TAG, "Wi-Fi connecting");

    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        xSemaphoreTake(broker_lock, portMAX_DELAY);
        wifi_state = WIFI_RETRY_PENDING;
        wifi_disconnect_reason = 0;
        xSemaphoreGive(broker_lock);
        ESP_LOGW(TAG, "Wi-Fi connect request failed (%s); retrying in %d s",
                 esp_err_to_name(err), WIFI_RETRY_SECONDS);
        schedule_wifi_retry();
    }
}

static void on_network_event(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    if (base == HOUSE_WIFI_RETRY_EVENT) {
        xSemaphoreTake(broker_lock, portMAX_DELAY);
        const bool retry_pending = wifi_state == WIFI_RETRY_PENDING;
        xSemaphoreGive(broker_lock);
        if (retry_pending) {
            connect_wifi();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        connect_wifi();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        const wifi_event_sta_connected_t *event = event_data;
        xSemaphoreTake(broker_lock, portMAX_DELAY);
        wifi_state = WIFI_WAITING_FOR_IPV4;
        wifi_disconnect_reason = 0;
        xSemaphoreGive(broker_lock);
        esp_timer_stop(wifi_retry_timer);
        ESP_LOGI(TAG, "Wi-Fi linked to AP (channel %u), waiting for IPv4", (unsigned)event->channel);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = event_data;
        xSemaphoreTake(broker_lock, portMAX_DELAY);
        wifi_state = WIFI_RETRY_PENDING;
        wifi_disconnect_reason = event->reason;
        xSemaphoreGive(broker_lock);
        ESP_LOGW(TAG, "Wi-Fi disconnected (reason %u); retrying in %d s",
                 (unsigned)event->reason, WIFI_RETRY_SECONDS);
        schedule_wifi_retry();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = event_data;
        ESP_LOGI(TAG, "Wi-Fi connected, IPv4 " IPSTR, IP2STR(&event->ip_info.ip));
        xSemaphoreTake(broker_lock, portMAX_DELAY);
        wifi_state = WIFI_ONLINE;
        wifi_ipv4 = event->ip_info.ip;
        esp_err_t err = connect_broker();
        xSemaphoreGive(broker_lock);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Start MQTT: %s", esp_err_to_name(err));
        }
    }
}

esp_err_t house_mqtt_get_wifi_status(char *status, size_t size)
{
    if (!status || !size) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!broker_lock) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(broker_lock, portMAX_DELAY);
    const wifi_connection_state_t state = wifi_state;
    const esp_ip4_addr_t ip = wifi_ipv4;
    const unsigned reason = wifi_disconnect_reason;
    xSemaphoreGive(broker_lock);

    int length;
    switch (state) {
    case WIFI_ONLINE:
        length = snprintf(status, size, "Wi-Fi connected, IPv4 " IPSTR, IP2STR(&ip));
        break;
    case WIFI_WAITING_FOR_IPV4:
        length = snprintf(status, size, "Wi-Fi linked to AP, waiting for IPv4");
        break;
    case WIFI_RETRY_PENDING:
        length = snprintf(status, size, "Wi-Fi retry pending (disconnect reason %u)", reason);
        break;
    case WIFI_CONNECTING:
        length = snprintf(status, size, "Wi-Fi connecting");
        break;
    case WIFI_SETUP_FAILED:
        length = snprintf(status, size, "Wi-Fi startup failed; see the boot log");
        break;
    default:
        length = snprintf(status, size, "Wi-Fi not configured; set the SSID in mqtt_local_config.h");
        break;
    }
    return length >= 0 && (size_t)length < size ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

esp_err_t house_mqtt_get_broker_ip(char ip[HOUSE_MQTT_IP_SIZE])
{
    if (!broker_lock) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(broker_lock, portMAX_DELAY);
    memcpy(ip, broker_ip, sizeof(broker_ip));
    xSemaphoreGive(broker_lock);
    return ESP_OK;
}

esp_err_t house_mqtt_set_broker_ip(const char *ip)
{
    if (!broker_lock) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!is_ipv4(ip)) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(broker_lock, portMAX_DELAY);
    esp_err_t err = nvs_set_str(settings, BROKER_IP_KEY, ip);
    if (err == ESP_OK) {
        err = nvs_commit(settings);
    }
    if (err == ESP_OK) {
        if (client && strcmp(broker_ip, ip) != 0) {
            esp_mqtt_client_stop(client);
            esp_mqtt_client_destroy(client);
            client = NULL;
            atomic_store(&mqtt_connected, false);
            request_length = 0;
        }
        strlcpy(broker_ip, ip, sizeof(broker_ip));
        esp_err_t connect_err = connect_broker();
        if (connect_err != ESP_OK) {
            ESP_LOGW(TAG, "Broker IP saved, but MQTT could not start: %s", esp_err_to_name(connect_err));
        }
    }
    xSemaphoreGive(broker_lock);
    return err;
}

esp_err_t house_mqtt_start(house_mqtt_read_sample_t read_sample)
{
    light_lock = xSemaphoreCreateMutex();
    if (!light_lock) {
        return ESP_ERR_NO_MEM;
    }
    ESP_RETURN_ON_ERROR(nvs_flash_init(), TAG, "initialize NVS");
    ESP_RETURN_ON_ERROR(nvs_open("house_mqtt", NVS_READWRITE, &settings), TAG, "open MQTT settings");
    broker_lock = xSemaphoreCreateMutex();
    if (!broker_lock) {
        nvs_close(settings);
        return ESP_ERR_NO_MEM;
    }
    char saved_ip[HOUSE_MQTT_IP_SIZE];
    size_t length = sizeof(saved_ip);
    esp_err_t err = nvs_get_str(settings, BROKER_IP_KEY, saved_ip, &length);
    if (err == ESP_OK && is_ipv4(saved_ip)) {
        strlcpy(broker_ip, saved_ip, sizeof(broker_ip));
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Invalid saved broker IP; using the firmware default");
    }
    read_environment = read_sample;
    ESP_LOGI(TAG, "MQTT broker configured at %s:%d; use 'wifi status' to check Wi-Fi", broker_ip, MQTT_PORT);

    if (!MINICENTER_WIFI_SSID[0]) {
        ESP_LOGW(TAG, "Wi-Fi not started; set MINICENTER_WIFI_SSID in mqtt_local_config.h");
        return ESP_OK;
    }
    wifi_state = WIFI_SETUP_FAILED;
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "initialize TCP/IP");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "create network event loop");
    ESP_RETURN_ON_FALSE(esp_netif_create_default_wifi_sta(), ESP_ERR_NO_MEM, TAG, "create Wi-Fi station");
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "initialize Wi-Fi");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "set RAM Wi-Fi configuration");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "set Wi-Fi station mode");
    wifi_config_t wifi = {
        .sta = {
            .ssid = MINICENTER_WIFI_SSID,
            .password = MINICENTER_WIFI_PASSWORD,
        },
    };
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &wifi), TAG, "set Wi-Fi credentials");
    const esp_timer_create_args_t retry_timer_args = {
        .callback = post_wifi_retry,
        .name = "wifi_retry",
    };
    ESP_RETURN_ON_ERROR(esp_timer_create(&retry_timer_args, &wifi_retry_timer), TAG, "create Wi-Fi retry timer");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(HOUSE_WIFI_RETRY_EVENT, HOUSE_WIFI_RETRY_CONNECT,
                                                  on_network_event, NULL), TAG, "register Wi-Fi retry handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_START, on_network_event, NULL),
                        TAG, "register Wi-Fi start handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, on_network_event, NULL),
                        TAG, "register Wi-Fi connected handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_network_event, NULL),
                        TAG, "register Wi-Fi disconnect handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_network_event, NULL),
                        TAG, "register Wi-Fi IP handler");
    wifi_state = WIFI_CONNECTING;
    err = esp_wifi_start();
    if (err != ESP_OK) {
        wifi_state = WIFI_SETUP_FAILED;
        return err;
    }
    ESP_RETURN_ON_FALSE(xTaskCreate(publish_environment_task, "mqtt_env", 4096, NULL, 5, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "create MQTT environment task");
    return ESP_OK;
}
