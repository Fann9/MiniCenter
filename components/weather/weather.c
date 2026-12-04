/* SPDX-License-Identifier: CC0-1.0 */

#include "weather.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "psa/crypto.h"

#if __has_include("weather_local_config.h")
#include "weather_local_config.h"
#endif

#ifndef WEATHER_PUBLIC_KEY
#define WEATHER_PUBLIC_KEY ""
#endif
#ifndef WEATHER_PRIVATE_KEY
#define WEATHER_PRIVATE_KEY ""
#endif
#ifndef WEATHER_LOCATION
#define WEATHER_LOCATION "福建福州"
#endif
#ifndef WEATHER_DAYS
#define WEATHER_DAYS 3
#endif

_Static_assert(WEATHER_DAYS >= 1 && WEATHER_DAYS <= 15, "WEATHER_DAYS must be between 1 and 15");

#define WEATHER_API "https://api.seniverse.com/v3/weather/"
#define SIGNATURE_TTL_SECONDS 300
#define SYNC_TIMEOUT_MS 15000
#define HTTPS_TIMEOUT_MS 10000
#define MIN_REQUEST_INTERVAL_MS 1100
#define FUZHOU_OFFSET_SECONDS (8 * 60 * 60)
#define MAX_RESPONSE_DAYS (WEATHER_DAYS < WEATHER_DISPLAY_DAYS ? WEATHER_DISPLAY_DAYS : WEATHER_DAYS)
#define RESPONSE_CAPACITY (1024 + 768 * MAX_RESPONSE_DAYS)

static const char *const TAG = "weather";
static atomic_bool request_running;
static atomic_bool clock_synced;
static portMUX_TYPE snapshot_lock = portMUX_INITIALIZER_UNLOCKED;
static weather_snapshot_t latest_weather;

typedef struct {
    char *body;
    size_t length;
    bool overflow;
} weather_response_t;

static esp_err_t sync_clock(void)
{
    static bool sntp_started;

    if (!sntp_started) {
        const esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        const esp_err_t err = esp_netif_sntp_init(&config);
        if (err != ESP_OK) {
            return err;
        }
        sntp_started = true;
    }
    if (!atomic_load(&clock_synced)) {
        const esp_err_t err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(SYNC_TIMEOUT_MS));
        if (err != ESP_OK) {
            return err;
        }
        atomic_store(&clock_synced, true);
    }
    return ESP_OK;
}

time_t weather_local_time(void)
{
    return atomic_load(&clock_synced) ? time(NULL) + FUZHOU_OFFSET_SECONDS : 0;
}

weather_snapshot_t weather_read_snapshot(void)
{
    taskENTER_CRITICAL(&snapshot_lock);
    const weather_snapshot_t snapshot = latest_weather;
    taskEXIT_CRITICAL(&snapshot_lock);
    return snapshot;
}

static bool url_encode(const char *input, char *out, size_t capacity)
{
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)input; *p; ++p) {
        const bool unreserved = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                                (*p >= '0' && *p <= '9') || strchr("-._~", *p);
        const size_t written = unreserved ? 1 : 3;
        if (capacity <= written) {
            return false;
        }
        if (unreserved) {
            *out++ = (char)*p;
        } else {
            *out++ = '%';
            *out++ = hex[*p >> 4];
            *out++ = hex[*p & 0x0f];
        }
        capacity -= written;
    }
    *out = '\0';
    return true;
}

static bool create_signature(const char *auth, char *signature, size_t capacity)
{
    if (psa_crypto_init() != PSA_SUCCESS) {
        return false;
    }

    const psa_algorithm_t algorithm = PSA_ALG_HMAC(PSA_ALG_SHA_1);
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attributes, algorithm);

    mbedtls_svc_key_id_t key;
    const psa_status_t imported = psa_import_key(&attributes, (const uint8_t *)WEATHER_PRIVATE_KEY,
                                                 strlen(WEATHER_PRIVATE_KEY), &key);
    if (imported != PSA_SUCCESS) {
        return false;
    }
    uint8_t digest[PSA_HASH_LENGTH(PSA_ALG_SHA_1)];
    size_t digest_length = 0;
    const psa_status_t status = psa_mac_compute(key, algorithm, (const uint8_t *)auth, strlen(auth),
                                                digest, sizeof(digest), &digest_length);
    psa_destroy_key(key);
    if (status != PSA_SUCCESS || digest_length != sizeof(digest)) {
        return false;
    }

    unsigned char encoded[4 * ((sizeof(digest) + 2) / 3) + 1];
    size_t encoded_length;
    return mbedtls_base64_encode(encoded, sizeof(encoded), &encoded_length, digest, digest_length) == 0 &&
           url_encode((const char *)encoded, signature, capacity);
}

static esp_err_t receive_body(esp_http_client_event_t *event)
{
    if (event->event_id == HTTP_EVENT_ON_DATA && event->data_len > 0) {
        weather_response_t *response = event->user_data;
        size_t length = event->data_len;
        if (length >= RESPONSE_CAPACITY - response->length) {
            response->overflow = true;
        } else if (!response->overflow) {
            memcpy(response->body + response->length, event->data, length);
            response->length += length;
        }
    }
    return ESP_OK;
}

static const char *json_string(const cJSON *object, const char *name)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsString(item) ? item->valuestring : NULL;
}

static bool json_int(const cJSON *object, const char *name, int min, int max, int *value)
{
    const char *text = json_string(object, name);
    if (!text || !*text) {
        return false;
    }
    char *end;
    const long number = strtol(text, &end, 10);
    if (text == end || *end || number < min || number > max) {
        return false;
    }
    *value = (int)number;
    return true;
}

static weather_condition_t weather_condition(const cJSON *now)
{
    int code;
    if (!json_int(now, "code", 0, 99, &code)) {
        return WEATHER_CONDITION_UNKNOWN;
    }
    if (code <= 3) {
        return WEATHER_CONDITION_SUNNY;
    }
    if (code <= 8) {
        return WEATHER_CONDITION_CLOUDY;
    }
    if (code == 9) {
        return WEATHER_CONDITION_OVERCAST;
    }
    if (code <= 20) {
        return WEATHER_CONDITION_RAIN;
    }
    if (code == 30) {
        return WEATHER_CONDITION_FOG;
    }
    return WEATHER_CONDITION_UNKNOWN;
}

static bool is_fuzhou(const cJSON *location)
{
    const char *city = json_string(location, "name");
    const char *path = json_string(location, "path");
    return city && !strcmp(city, "福州") && path && strstr(path, "福建");
}

static void save_current(const cJSON *result)
{
    const cJSON *now = cJSON_GetObjectItemCaseSensitive(result, "now");
    int temperature;
    if (is_fuzhou(cJSON_GetObjectItemCaseSensitive(result, "location")) &&
        json_int(now, "temperature", -90, 70, &temperature)) {
        const weather_condition_t condition = weather_condition(now);
        taskENTER_CRITICAL(&snapshot_lock);
        latest_weather.current_c = temperature;
        latest_weather.condition = condition;
        latest_weather.current_valid = true;
        taskEXIT_CRITICAL(&snapshot_lock);
    }
}

static void save_forecast(const cJSON *result)
{
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(result, "daily");
    const cJSON *location = cJSON_GetObjectItemCaseSensitive(result, "location");
    const char *city = json_string(location, "name");
    if (!cJSON_IsArray(daily) || !cJSON_GetArraySize(daily)) {
        ESP_LOGW(TAG, "Weather API returned no daily forecast");
        return;
    }
    const bool display_city = is_fuzhou(location);
    weather_day_t days[WEATHER_DISPLAY_DAYS] = {0};
    size_t stored_days = 0;
    ESP_LOGI(TAG, "%s逐日预报 · 数据来源：心知天气", city ? city : WEATHER_LOCATION);
    const cJSON *day;
    cJSON_ArrayForEach(day, daily) {
        const char *date = json_string(day, "date");
        const char *day_text = json_string(day, "text_day");
        const char *night_text = json_string(day, "text_night");
        int high;
        int low;
        if (!date || strlen(date) != sizeof(days[0].date) - 1 || !day_text || !night_text ||
            !json_int(day, "low", -90, 70, &low) || !json_int(day, "high", -90, 70, &high) || low > high) {
            ESP_LOGW(TAG, "Weather API returned an incomplete daily forecast");
            continue;
        }
        ESP_LOGI(TAG, "%s 白天 %s 夜间 %s 低温 %d°C 高温 %d°C", date, day_text, night_text, low, high);
        if (display_city && stored_days < WEATHER_DISPLAY_DAYS) {
            weather_day_t *entry = &days[stored_days++];
            memcpy(entry->date, date, sizeof(entry->date));
            entry->high_c = high;
            entry->low_c = low;
        }
    }
    if (stored_days) {
        taskENTER_CRITICAL(&snapshot_lock);
        memcpy(latest_weather.days, days, sizeof(days));
        taskEXIT_CRITICAL(&snapshot_lock);
    }
}

typedef void (*weather_response_handler_t)(const cJSON *result);

static void handle_response(const char *body, int http_status, weather_response_handler_t handler)
{
    cJSON *root = cJSON_Parse(body);
    if (http_status != 200) {
        const char *code = json_string(root, "status_code");
        ESP_LOGW(TAG, "Weather API HTTP %d (%s)", http_status, code ? code : "no API status");
    } else {
        const cJSON *results = cJSON_GetObjectItemCaseSensitive(root, "results");
        const cJSON *result = cJSON_GetArrayItem(results, 0);
        if (cJSON_IsObject(result)) {
            handler(result);
        } else {
            ESP_LOGW(TAG, "Weather API returned no results");
        }
    }
    cJSON_Delete(root);
}

static void request_weather(const char *endpoint, const char *location, const char *query,
                            weather_response_handler_t handler)
{
    char auth[96];
    char signature[85];
    const int auth_length = snprintf(auth, sizeof(auth), "ts=%" PRId64 "&ttl=%d&uid=%s",
                                     (int64_t)time(NULL), SIGNATURE_TTL_SECONDS, WEATHER_PUBLIC_KEY);
    if (auth_length < 0 || (size_t)auth_length >= sizeof(auth) ||
        !create_signature(auth, signature, sizeof(signature))) {
        ESP_LOGW(TAG, "Could not prepare signed weather request");
        return;
    }
    char url[448];
    const int url_length = snprintf(url, sizeof(url),
                                    WEATHER_API "%s?%s&sig=%s&location=%s&language=zh-Hans&unit=c%s",
                                    endpoint, auth, signature, location, query);
    if (url_length < 0 || (size_t)url_length >= sizeof(url)) {
        ESP_LOGW(TAG, "Weather URL too long");
        return;
    }

    weather_response_t response = {.body = malloc(RESPONSE_CAPACITY)};
    if (!response.body) {
        ESP_LOGW(TAG, "Could not allocate weather response buffer");
        return;
    }
    const esp_http_client_config_t config = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = HTTPS_TIMEOUT_MS,
        .disable_auto_redirect = true,
        .event_handler = receive_body,
        .user_data = &response,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client) {
        const esp_err_t err = esp_http_client_perform(client);
        const int status = esp_http_client_get_status_code(client);
        esp_http_client_cleanup(client);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Weather HTTPS request failed (%s)", esp_err_to_name(err));
        } else if (response.overflow) {
            ESP_LOGW(TAG, "Weather response exceeded buffer capacity");
        } else {
            response.body[response.length] = '\0';
            handle_response(response.body, status, handler);
        }
    } else {
        ESP_LOGW(TAG, "Could not initialize weather HTTPS client");
    }
    free(response.body);
}

static bool have_api_keys(void)
{
    return WEATHER_PUBLIC_KEY[0] && WEATHER_PRIVATE_KEY[0];
}

static void fetch_weather(bool from_display)
{
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (!sta || !esp_netif_is_netif_up(sta) || esp_netif_get_ip_info(sta, &info) != ESP_OK || !info.ip.addr) {
        ESP_LOGW(TAG, "Connect Wi-Fi before requesting weather");
        return;
    }
    const esp_err_t err = sync_clock();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SNTP sync failed (%s); send weather to retry", esp_err_to_name(err));
        return;
    }
    if (!have_api_keys()) {
        return;
    }

    char location[160];
    if (!url_encode(WEATHER_LOCATION, location, sizeof(location))) {
        ESP_LOGW(TAG, "Could not encode weather location");
        return;
    }
    if (from_display) {
        request_weather("now.json", location, "", save_current);
        // The free plan permits one request per second.
        vTaskDelay(pdMS_TO_TICKS(MIN_REQUEST_INTERVAL_MS) + 1);
    }
    char query[32];
    snprintf(query, sizeof(query), "&start=0&days=%d", from_display ? WEATHER_DISPLAY_DAYS : WEATHER_DAYS);
    request_weather("daily.json", location, query, save_forecast);
}

static void weather_task(void *arg)
{
    fetch_weather(arg != NULL);
    // Space out successive requests, including manual commands and page refreshes.
    vTaskDelay(pdMS_TO_TICKS(MIN_REQUEST_INTERVAL_MS) + 1);
    atomic_store(&request_running, false);
    vTaskDelete(NULL);
}

static esp_err_t start_request(bool from_display)
{
    static bool display_request;
    if (atomic_exchange(&request_running, true)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(weather_task, "weather", 6144, from_display ? &display_request : NULL, 4, NULL) != pdPASS) {
        atomic_store(&request_running, false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t weather_request(void)
{
    return have_api_keys() ? start_request(false) : ESP_ERR_NOT_FOUND;
}

void weather_refresh_display(void)
{
    const esp_err_t err = start_request(true);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "Could not start weather page refresh (%s)", esp_err_to_name(err));
    }
}
