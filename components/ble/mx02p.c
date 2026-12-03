/* SPDX-License-Identifier: CC0-1.0 */

#include "mx02p.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MX_UART UART_NUM_1
#define MX_BAUD 115200
#define MX_RX_BUFFER_SIZE 2048
#define MX_LINE_SIZE 192
#define MX_MAC_LENGTH 12
#define MX_REPLY_MS 1000
#define MX_SCAN_MS 8000
#define MX_SCAN_LOG_ROWS 6
#define MX_CONNECT_MS 12000
#define MX_LINK_POLL_MS 100
#define MX_LAMP_CHANGED (1U << 0)
#define MX_CONNECT_REQUESTED (1U << 1)

static const char *const TAG = "mx02p";
static const char target_name[] = "xixi_kanbudaow";
static const char target_mac[] = "0C3D5EC3BECD";
static TaskHandle_t worker;
static atomic_bool lamp_on;

typedef struct {
    char mac[MX_MAC_LENGTH + 1];
    unsigned address_type;
} scan_peer_t;

static esp_err_t write_uart(const void *data, size_t size)
{
    int written = uart_write_bytes(MX_UART, data, size);
    ESP_RETURN_ON_FALSE(written == (int)size, ESP_FAIL, TAG, "UART1 write failed");
    return uart_wait_tx_done(MX_UART, pdMS_TO_TICKS(MX_REPLY_MS));
}

static bool has_prefix(const char *line, const char *prefix)
{
    return strncmp(line, prefix, strlen(prefix)) == 0;
}

static bool read_line(char line[MX_LINE_SIZE], TickType_t start, TickType_t timeout)
{
    size_t length = 0;
    bool overflow = false;
    TickType_t elapsed = xTaskGetTickCount() - start;
    while (elapsed < timeout) {
        uint8_t ch;
        if (uart_read_bytes(MX_UART, &ch, 1, timeout - elapsed) != 1) {
            return false;
        }
        if (ch == '\n') {
            if (length && !overflow) {
                line[length] = '\0';
                return true;
            }
            length = 0;
            overflow = false;
        } else if (ch != '\r') {
            if (length < MX_LINE_SIZE - 1) {
                line[length++] = (char)ch;
            } else {
                overflow = true;
            }
        }
        elapsed = xTaskGetTickCount() - start;
    }
    return false;
}

static esp_err_t query(const char *command, const char *prefix, char line[MX_LINE_SIZE])
{
    ESP_RETURN_ON_ERROR(write_uart(command, strlen(command)), TAG, "send AT query");
    const TickType_t start = xTaskGetTickCount();
    while (read_line(line, start, pdMS_TO_TICKS(MX_REPLY_MS))) {
        if (has_prefix(line, prefix)) {
            return ESP_OK;
        }
        if (strcmp(line, "ERROR") == 0) {
            return ESP_ERR_INVALID_RESPONSE;
        }
    }
    return ESP_ERR_TIMEOUT;
}

static esp_err_t check_profile(void)
{
    char line[MX_LINE_SIZE];
    // MX-02P may finish starting before ESP32 opens UART1. Check the live AT port.
    vTaskDelay(pdMS_TO_TICKS(400));
    esp_err_t ret = ESP_ERR_TIMEOUT;
    for (int attempt = 0; attempt < 3 && ret != ESP_OK; ++attempt) {
        ret = query("AT+VER?\r\n", "+VER:", line);
    }
    ESP_RETURN_ON_ERROR(ret, TAG, "no MX-02P version reply: check baud, UART wiring and CDS level");
    ESP_LOGI(TAG, "AT reply: %s", line);

    static const struct {
        const char *request;
        const char *prefix;
        const char *uuid;
    } profile[] = {
        {"AT+UUIDS?\r\n", "+UUIDS:", "FFF0"},
        {"AT+UUIDW?\r\n", "+UUIDW:", "FFF2"},
    };
    for (size_t i = 0; i < sizeof(profile) / sizeof(profile[0]); ++i) {
        ESP_RETURN_ON_ERROR(query(profile[i].request, profile[i].prefix, line), TAG, "read MX-02P UUID");
        ESP_LOGI(TAG, "AT reply: %s", line);
        const char *uuid = line + strlen(profile[i].prefix);
        uuid += strspn(uuid, " \t");
        ESP_RETURN_ON_FALSE(strcasecmp(uuid, profile[i].uuid) == 0, ESP_ERR_INVALID_STATE,
                            TAG, "unexpected MX-02P UUID, expected %s", profile[i].uuid);
    }
    return ESP_OK;
}

static esp_err_t scan_target(scan_peer_t *target)
{
    static const char command[] = "AT+SCAN=1\r\n";
    ESP_RETURN_ON_ERROR(write_uart(command, sizeof(command) - 1), TAG, "start BLE scan");
    char line[MX_LINE_SIZE];
    unsigned rows = 0;
    unsigned decoded_rows = 0;
    const TickType_t start = xTaskGetTickCount();
    while (read_line(line, start, pdMS_TO_TICKS(MX_SCAN_MS))) {
        if (strcmp(line, "+SCAN END") == 0) {
            ESP_LOGI(TAG, "Scan complete: %u device rows decoded, %u lines received", decoded_rows, rows);
            return target->mac[0] ? ESP_OK : ESP_ERR_NOT_FOUND;
        }
        if (strcmp(line, "ERROR") == 0) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        if (strcmp(line, "+SCAN:") == 0) {
            continue;
        }
        if (++rows <= MX_SCAN_LOG_ROWS || strncasecmp(line, target_mac, MX_MAC_LENGTH) == 0) {
            ESP_LOGI(TAG, "AT scan reply: %s", line);
        }

        scan_peer_t peer = {0};
        int rssi;
        // The MX-02P scan response may omit the advertised name.
        if (sscanf(line, "%12[0-9a-fA-F] %u %d", peer.mac, &peer.address_type, &rssi) != 3 ||
            strlen(peer.mac) != MX_MAC_LENGTH || peer.address_type > 1) {
            continue;
        }
        ++decoded_rows;
        if (strcasecmp(peer.mac, target_mac) != 0) {
            continue;
        }
        ESP_RETURN_ON_FALSE(!target->mac[0] || target->address_type == peer.address_type,
                            ESP_ERR_INVALID_STATE, TAG, "conflicting address types for %s", target_mac);
        *target = peer;
    }
    return ESP_ERR_TIMEOUT;
}

static bool parse_link(const char *line, const char *prefix, char mac[MX_MAC_LENGTH + 1])
{
    unsigned link_type;
    return has_prefix(line, prefix) &&
           sscanf(line + strlen(prefix), " %u , %12[0-9a-fA-F]", &link_type, mac) == 2 &&
           strlen(mac) == MX_MAC_LENGTH;
}

static esp_err_t connect_target(const scan_peer_t *target)
{
    char command[40];
    int length = snprintf(command, sizeof(command), "AT+CONN=%s,%u\r\n", target->mac, target->address_type);
    ESP_RETURN_ON_FALSE(length > 0 && (size_t)length < sizeof(command), ESP_ERR_INVALID_ARG,
                        TAG, "invalid AT+CONN command length");
    ESP_LOGI(TAG, "Connecting to %s (address type %u)", target->mac, target->address_type);
    ESP_RETURN_ON_ERROR(write_uart(command, (size_t)length), TAG, "start BLE connection");
    char line[MX_LINE_SIZE];
    const TickType_t start = xTaskGetTickCount();
    while (read_line(line, start, pdMS_TO_TICKS(MX_CONNECT_MS))) {
        char mac[MX_MAC_LENGTH + 1];
        if (parse_link(line, "+CONNECTED:", mac) && strcasecmp(mac, target->mac) == 0) {
            ESP_LOGI(TAG, "AT event: %s", line);
            return ESP_OK;
        }
        if (strcmp(line, "+CONNECT TIMEOUT") == 0) {
            ESP_LOGW(TAG, "AT event: %s", line);
            return ESP_ERR_NOT_FOUND;
        }
        if (strcmp(line, "ERROR") == 0) {
            ESP_LOGW(TAG, "AT event: %s", line);
            return ESP_ERR_INVALID_RESPONSE;
        }
    }
    ESP_LOGW(TAG, "No final AT connection reply within %d ms", MX_CONNECT_MS);
    return ESP_ERR_TIMEOUT;
}

static esp_err_t verify_single_link(void)
{
    static const char command[] = "AT+DEV?\r\n";
    ESP_RETURN_ON_ERROR(write_uart(command, sizeof(command) - 1), TAG, "query active BLE links");
    char line[MX_LINE_SIZE];
    bool found = false;
    const TickType_t start = xTaskGetTickCount();
    while (read_line(line, start, pdMS_TO_TICKS(MX_REPLY_MS))) {
        if (has_prefix(line, "+DEV:")) {
            char mac[MX_MAC_LENGTH + 1];
            ESP_RETURN_ON_FALSE(parse_link(line, "+DEV:", mac) && strcasecmp(mac, target_mac) == 0,
                                ESP_ERR_INVALID_STATE, TAG, "unexpected active link reply: %s", line);
            found = true;
        } else if (has_prefix(line, "+CONNECTED:")) {
            char mac[MX_MAC_LENGTH + 1];
            ESP_RETURN_ON_FALSE(parse_link(line, "+CONNECTED:", mac) && strcasecmp(mac, target_mac) == 0,
                                ESP_ERR_INVALID_STATE, TAG, "another device connected");
        } else if (strcmp(line, "ERROR") == 0 || has_prefix(line, "+DISCONN:")) {
            return ESP_ERR_INVALID_STATE;
        }
    }
    return found ? ESP_OK : ESP_ERR_NOT_FOUND;
}

static esp_err_t connect_minilight(void)
{
    ESP_RETURN_ON_ERROR(check_profile(), TAG, "MX-02P setup check failed");
    ESP_LOGI(TAG, "Scanning for %s (%s)", target_name, target_mac);
    scan_peer_t target = {0};
    esp_err_t scan_result = scan_target(&target);
    if (scan_result == ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "Target %s absent from scan; trying direct AT connection", target_mac);
        memcpy(target.mac, target_mac, sizeof(target.mac));
    } else {
        ESP_RETURN_ON_ERROR(scan_result, TAG, "scan for MiniLight address %s", target_mac);
    }
    ESP_RETURN_ON_ERROR(connect_target(&target), TAG, "connect to MiniLight");
    ESP_RETURN_ON_ERROR(verify_single_link(), TAG, "check active BLE connection");
    ESP_LOGI(TAG, "MiniLight connected at %s", target.mac);
    return ESP_OK;
}

static esp_err_t check_link_events(char line[MX_LINE_SIZE], size_t *length)
{
    uint8_t received[64];
    int count;
    while ((count = uart_read_bytes(MX_UART, received, sizeof(received), 0)) > 0) {
        for (int i = 0; i < count; ++i) {
            const uint8_t ch = received[i];
            // Transparent UART data may precede a module event without a newline.
            if (ch == '+') {
                *length = 0;
            } else if (*length == 0 || ch == '\r') {
                continue;
            } else if (ch == '\n') {
                line[*length] = '\0';
                *length = 0;
                char mac[MX_MAC_LENGTH + 1];
                if (has_prefix(line, "+DISCONN:") ||
                    (parse_link(line, "+CONNECTED:", mac) && strcasecmp(mac, target_mac) != 0)) {
                    ESP_LOGW(TAG, "AT event: %s", line);
                    return ESP_ERR_INVALID_STATE;
                }
                continue;
            } else if (*length == MX_LINE_SIZE - 1) {
                *length = 0;
                continue;
            }
            line[(*length)++] = (char)ch;
        }
    }
    return count == 0 ? ESP_OK : ESP_FAIL;
}

static esp_err_t sync_lamp(void)
{
    static const uint8_t on_frame[] = {0xee, 0x60, 0xf5, 0xc3, 0x86, 0xff};
    static const uint8_t off_frame[] = {0xee, 0x60, 0x00, 0x00, 0x00, 0xff};
    char line[MX_LINE_SIZE];
    size_t length = 0;
    bool synced = false;
    bool last_on = false;
    while (true) {
        ESP_RETURN_ON_ERROR(check_link_events(line, &length), TAG, "MiniLight link unavailable");
        const bool on = atomic_load(&lamp_on);
        if (!synced || on != last_on) {
            ESP_RETURN_ON_ERROR(write_uart(on ? on_frame : off_frame, sizeof(on_frame)),
                                TAG, "send MiniLight lamp frame");
            ESP_LOGI(TAG, "MiniLight %s frame sent", on ? "on" : "off");
            synced = true;
            last_on = on;
        }

        uint32_t requests;
        if (xTaskNotifyWait(0, UINT32_MAX, &requests, pdMS_TO_TICKS(MX_LINK_POLL_MS)) == pdTRUE &&
            (requests & MX_CONNECT_REQUESTED)) {
            ESP_LOGI(TAG, "MiniLight already connected");
        }
    }
}

static esp_err_t run_session(void)
{
    const uart_config_t config = {
        .baud_rate = MX_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t ret = uart_driver_install(MX_UART, MX_RX_BUFFER_SIZE, 0, 0, NULL, 0);
    if (ret == ESP_OK) {
        ret = uart_param_config(MX_UART, &config);
        if (ret == ESP_OK) {
            ret = uart_set_pin(MX_UART, GPIO_NUM_4, GPIO_NUM_35, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        }
        if (ret == ESP_OK) {
            ret = connect_minilight();
        }
        if (ret == ESP_OK) {
            ret = sync_lamp();
        }
        uart_driver_delete(MX_UART);
    }
    return ret;
}

static void mx02p_task(void *arg)
{
    while (true) {
        esp_err_t err = run_session();
        ESP_LOGW(TAG, "MiniLight disabled (%s); send ble to retry", esp_err_to_name(err));

        uint32_t requests;
        do {
            xTaskNotifyWait(0, UINT32_MAX, &requests, portMAX_DELAY);
        } while (!(requests & MX_CONNECT_REQUESTED));
    }
}

esp_err_t mx02p_start(void)
{
    return xTaskCreate(mx02p_task, "ble", 4096, NULL, 5, &worker) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void mx02p_set_lamp(bool on)
{
    atomic_store(&lamp_on, on);
    if (worker) {
        xTaskNotify(worker, MX_LAMP_CHANGED, eSetBits);
    }
}

bool mx02p_request_connection(void)
{
    return worker && xTaskNotify(worker, MX_CONNECT_REQUESTED, eSetBits) == pdPASS;
}
