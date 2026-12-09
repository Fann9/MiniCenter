/* SPDX-License-Identifier: CC0-1.0 */

#include "wifi_clock.h"

#include <stdatomic.h>
#include <time.h>

#include "bt_speaker.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

#if __has_include("wifi_clock_local_config.h")
#include "wifi_clock_local_config.h"
#endif
#ifndef MINICENTER_WIFI_SSID
#define MINICENTER_WIFI_SSID ""
#endif
#ifndef MINICENTER_WIFI_PASSWORD
#define MINICENTER_WIFI_PASSWORD ""
#endif

#define STARTUP_DELAY_MS 3000
#define STATION_EVENT_TIMEOUT_MS 1000
#define CONNECTION_TIMEOUT_MS 12000
#define SNTP_TIMEOUT_MS 15000
#define WIFI_CLOCK_STATIC_RX_BUFFERS 6
#define BUSY_RECHECK_MS 5000
#define QUICK_RETRY_DELAY_MS 5000
#define RETRY_DELAY_MS 60000
#define SYNC_INTERVAL_MS (60 * 60 * 1000)
#define CHINA_UTC_OFFSET_SECONDS (8 * 60 * 60)
#define SECONDS_PER_DAY (24 * 60 * 60)
#define GOT_IPV4 BIT0
#define WIFI_DISCONNECTED BIT1
#define WIFI_QUICK_RETRY BIT2
#define WIFI_STARTED BIT3
#define WIFI_STOPPED BIT4

static bool is_auth_timeout(uint8_t reason)
{
    return reason == WIFI_REASON_AUTH_EXPIRE || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
           reason == WIFI_REASON_HANDSHAKE_TIMEOUT;
}

static const char *const TAG = "wifi_clock";
static atomic_bool clock_synced;

int wifi_clock_get_minutes(void)
{
    if (!atomic_load(&clock_synced)) {
        return -1;
    }
    const time_t local = time(NULL) + CHINA_UTC_OFFSET_SECONDS;
    return (int)(local % SECONDS_PER_DAY / 60);
}

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    EventGroupHandle_t events = arg;
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        ESP_LOGI(TAG, "Wi-Fi IPv4 " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(events, GOT_IPV4);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        const bool auth_timeout = is_auth_timeout(event->reason);
        const bool unspecified = event->reason == WIFI_REASON_UNSPECIFIED;
        if (unspecified) {
            ESP_LOGW(TAG, "Wi-Fi disconnected (reason 1, unspecified), internal free heap %u bytes",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        } else if (auth_timeout) {
            ESP_LOGW(TAG, "Wi-Fi authentication or WPA handshake timed out (reason %u)", event->reason);
        } else {
            ESP_LOGW(TAG, "Wi-Fi disconnected (reason %u)", event->reason);
        }
        xEventGroupSetBits(events, WIFI_DISCONNECTED | ((auth_timeout || unspecified) ? WIFI_QUICK_RETRY : 0));
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        const wifi_event_sta_connected_t *event = data;
        ESP_LOGI(TAG, "Wi-Fi linked to AP (channel %u), waiting for IPv4", event->channel);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        xEventGroupSetBits(events, WIFI_STARTED);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_STOP) {
        xEventGroupSetBits(events, WIFI_STOPPED);
    }
}

static esp_err_t sync_time(void)
{
    const esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&config), TAG, "start SNTP");
    const esp_err_t result = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(SNTP_TIMEOUT_MS));
    esp_netif_sntp_deinit();
    if (result == ESP_OK) {
        atomic_store(&clock_synced, true);
        const int minutes = wifi_clock_get_minutes();
        ESP_LOGI(TAG, "SNTP synchronized, UTC+8 %02d:%02d", minutes / 60, minutes % 60);
    }
    return result;
}

static esp_err_t initialize_station(EventGroupHandle_t events)
{
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = false;
    init.static_rx_buf_num = WIFI_CLOCK_STATIC_RX_BUFFERS;
    wifi_config_t wifi = {.sta = {
        .ssid = MINICENTER_WIFI_SSID,
        .password = MINICENTER_WIFI_PASSWORD,
        .threshold.authmode = WIFI_AUTH_WPA2_PSK,
    }};
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "initialize Wi-Fi");
    esp_err_t ret;
    const esp_netif_config_t sta_config = ESP_NETIF_DEFAULT_WIFI_STA();
    esp_netif_t *sta = esp_netif_new(&sta_config);
    esp_event_handler_instance_t ip_handler = NULL;
    esp_event_handler_instance_t wifi_handler = NULL;

    ESP_GOTO_ON_FALSE(sta, ESP_ERR_NO_MEM, done, TAG, "allocate station network interface");
    ESP_GOTO_ON_ERROR(esp_netif_attach_wifi_station(sta), done, TAG, "attach station network interface");
    ESP_GOTO_ON_ERROR(esp_wifi_set_default_wifi_sta_handlers(), done, TAG, "set station event handlers");
    ESP_GOTO_ON_ERROR(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                      on_wifi_event, events, &ip_handler), done, TAG, "watch DHCP");
    ESP_GOTO_ON_ERROR(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                      on_wifi_event, events, &wifi_handler), done, TAG, "watch station events");
    ESP_GOTO_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), done, TAG, "store Wi-Fi settings in RAM");
    ESP_GOTO_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), done, TAG, "set station mode");
    ESP_GOTO_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &wifi), done, TAG, "set hotspot credentials");
    return ESP_OK;

done:
    if (wifi_handler) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_handler);
    }
    if (ip_handler) {
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, ip_handler);
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_deinit());
    if (sta) {
        esp_netif_destroy_default_wifi(sta);
    }
    return ret;
}

static esp_err_t connect_and_sync(EventGroupHandle_t events, bool *station_started, bool *retryable_disconnect)
{
    *retryable_disconnect = false;
    if (!*station_started) {
        xEventGroupClearBits(events, WIFI_STARTED);
        ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start Wi-Fi");
        *station_started = true;
        const EventBits_t bits = xEventGroupWaitBits(events, WIFI_STARTED, pdTRUE, pdFALSE,
                                                    pdMS_TO_TICKS(STATION_EVENT_TIMEOUT_MS));
        ESP_RETURN_ON_FALSE(bits & WIFI_STARTED, ESP_ERR_TIMEOUT, TAG, "wait for station start");
    } else {
        ESP_LOGI(TAG, "Reusing Wi-Fi station for retry");
    }

    const EventBits_t connection_events = GOT_IPV4 | WIFI_DISCONNECTED | WIFI_QUICK_RETRY;
    xEventGroupClearBits(events, connection_events);
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI(TAG, "Connecting to Wi-Fi for time synchronization (internal heap free %u bytes, largest block %u)",
             (unsigned)heap_caps_get_free_size(caps), (unsigned)heap_caps_get_largest_free_block(caps));
    ESP_RETURN_ON_ERROR(esp_wifi_connect(), TAG, "connect to hotspot");
    const EventBits_t bits = xEventGroupWaitBits(events, connection_events, pdTRUE, pdFALSE,
                                                pdMS_TO_TICKS(CONNECTION_TIMEOUT_MS));
    if (bits & WIFI_DISCONNECTED) {
        *retryable_disconnect = (bits & WIFI_QUICK_RETRY) != 0;
        return ESP_FAIL;
    }
    ESP_RETURN_ON_FALSE(bits & GOT_IPV4, ESP_ERR_TIMEOUT, TAG, "timed out waiting for Wi-Fi IPv4");
    return sync_time();
}

static void stop_station(EventGroupHandle_t events, bool *station_started)
{
    if (!*station_started) {
        return;
    }
    xEventGroupClearBits(events, WIFI_STOPPED);
    const esp_err_t result = esp_wifi_stop();
    if (result != ESP_OK) {
        ESP_LOGW(TAG, "Could not stop Wi-Fi station (%s)", esp_err_to_name(result));
        return;
    }
    *station_started = false;
    const EventBits_t bits = xEventGroupWaitBits(events, WIFI_STOPPED, pdTRUE, pdFALSE,
                                                pdMS_TO_TICKS(STATION_EVENT_TIMEOUT_MS));
    if (!(bits & WIFI_STOPPED)) {
        ESP_LOGW(TAG, "Timed out waiting for Wi-Fi station stop event");
    }
}

static void run_clock(void)
{
    if (!MINICENTER_WIFI_SSID[0]) {
        ESP_LOGW(TAG, "Wi-Fi clock disabled: missing local hotspot settings");
        return;
    }
    if (esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK) {
        ESP_LOGE(TAG, "Could not initialize the Wi-Fi clock network stack");
        return;
    }
    EventGroupHandle_t events = xEventGroupCreate();
    if (!events) {
        ESP_LOGE(TAG, "Could not allocate Wi-Fi events");
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(STARTUP_DELAY_MS));
    bool driver_ready = false;
    bool station_started = false;
    bool first_attempt = true;
    bool quick_retry_available = true;
    for (;;) {
        if (!first_attempt && bt_speaker_get_playback().playing) {
            stop_station(events, &station_started);
            vTaskDelay(pdMS_TO_TICKS(BUSY_RECHECK_MS));
            continue;
        }

        first_attempt = false;
        if (!driver_ready) {
            if (initialize_station(events) != ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(RETRY_DELAY_MS));
                continue;
            }
            driver_ready = true;
        }
        bool retryable_disconnect;
        const esp_err_t result = connect_and_sync(events, &station_started, &retryable_disconnect);
        if (result == ESP_OK) {
            stop_station(events, &station_started);
            quick_retry_available = true;
            vTaskDelay(pdMS_TO_TICKS(SYNC_INTERVAL_MS));
        } else {
            const bool quick_retry = retryable_disconnect && quick_retry_available;
            if (quick_retry) {
                quick_retry_available = false;
            } else {
                stop_station(events, &station_started);
            }
            const unsigned delay_ms = quick_retry ? QUICK_RETRY_DELAY_MS : RETRY_DELAY_MS;
            ESP_LOGW(TAG, "Clock sync failed (%s), next attempt after %u s when Bluetooth is idle",
                     esp_err_to_name(result), delay_ms / 1000);
            vTaskDelay(pdMS_TO_TICKS(delay_ms));
        }
    }
}

void wifi_clock_task(void *arg)
{
    run_clock();
    vTaskDelete(NULL);
}
