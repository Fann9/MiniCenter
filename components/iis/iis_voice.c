/* SPDX-License-Identifier: CC0-1.0 */

#include "iis_voice.h"

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"

#define VOICE_RATE_HZ 16000
#define PCM_BLOCK_MS 10
#define PCM_BLOCK_FRAMES (VOICE_RATE_HZ * PCM_BLOCK_MS / 1000)
#define AUDIO_VOLUME_STEP 5
#define PHRASE_GAP_MS 200
#define I2S_WRITE_TIMEOUT_MS 100
#define BT_BUFFER_BYTES (16 * 1024)
#define BT_PREFILL_PACKETS 3
#define BT_PREFILL_WAIT_MS 35

typedef struct {
    int16_t left;
    int16_t right;
} pcm_frame_t;

typedef struct {
    uint32_t generation;
    unsigned rate;
    unsigned channels;
} bt_stream_t;

typedef struct {
    uint32_t generation;
    uint8_t pcm[];
} bt_packet_t;

typedef struct {
    i2s_chan_handle_t tx;
    unsigned rate;
    bool enabled;
} audio_output_t;

static const char *const TAG = "iis_voice";
static QueueHandle_t requests;
static RingbufHandle_t bt_buffer;
static TaskHandle_t audio_worker;
static bool voice_available;
static portMUX_TYPE bt_lock = portMUX_INITIALIZER_UNLOCKED;
static bt_stream_t bt_stream;
static atomic_int volume_percent = 25;
static atomic_uint bt_pcm_bytes;
static atomic_uint bt_frames_written;
static atomic_uint bt_packets_dropped;

static bt_stream_t read_bt_stream(void)
{
    taskENTER_CRITICAL(&bt_lock);
    const bt_stream_t stream = bt_stream;
    taskEXIT_CRITICAL(&bt_lock);
    return stream;
}

iis_bt_audio_status_t iis_audio_get_bt_status(void)
{
    const bt_stream_t stream = read_bt_stream();
    return (iis_bt_audio_status_t){
        .sample_rate = stream.rate,
        .channels = stream.channels,
        .pcm_bytes = atomic_load_explicit(&bt_pcm_bytes, memory_order_relaxed),
        .frames_written = atomic_load_explicit(&bt_frames_written, memory_order_relaxed),
        .packets_dropped = atomic_load_explicit(&bt_packets_dropped, memory_order_relaxed),
    };
}

void iis_audio_set_bt_stream(unsigned sample_rate, unsigned channels)
{
    if (!audio_worker) {
        return;
    }
    taskENTER_CRITICAL(&bt_lock);
    if (bt_stream.rate != sample_rate || bt_stream.channels != channels) {
        ++bt_stream.generation;
        bt_stream.rate = sample_rate;
        bt_stream.channels = channels;
    }
    taskEXIT_CRITICAL(&bt_lock);
    xTaskNotifyGive(audio_worker);
}

void iis_audio_submit_bt_pcm(const uint8_t *data, size_t size)
{
    if (!size) {
        return;
    }
    atomic_fetch_add_explicit(&bt_pcm_bytes, size, memory_order_relaxed);
    const bt_stream_t stream = read_bt_stream();
    if (!stream.rate || (stream.channels != 1 && stream.channels != 2)) {
        atomic_fetch_add_explicit(&bt_packets_dropped, 1, memory_order_relaxed);
        return;
    }
    const size_t frame_size = stream.channels * sizeof(int16_t);
    size -= size % frame_size;
    if (!size || size > xRingbufferGetMaxItemSize(bt_buffer) - sizeof(bt_packet_t)) {
        atomic_fetch_add_explicit(&bt_packets_dropped, 1, memory_order_relaxed);
        return;
    }
    void *item;
    if (xRingbufferSendAcquire(bt_buffer, &item, sizeof(bt_packet_t) + size, 0) == pdTRUE) {
        bt_packet_t *packet = item;
        packet->generation = stream.generation;
        memcpy(packet->pcm, data, size);
        xRingbufferSendComplete(bt_buffer, packet);
        xTaskNotifyGive(audio_worker);
    } else {
        atomic_fetch_add_explicit(&bt_packets_dropped, 1, memory_order_relaxed);
    }
}

static esp_err_t select_output_rate(audio_output_t *output, unsigned rate)
{
    if (output->rate != rate) {
        if (output->enabled) {
            ESP_RETURN_ON_ERROR(i2s_channel_disable(output->tx), TAG, "stop I2S before clock change");
            output->enabled = false;
        }
        const i2s_std_clk_config_t clock = I2S_STD_CLK_DEFAULT_CONFIG(rate);
        ESP_RETURN_ON_ERROR(i2s_channel_reconfig_std_clock(output->tx, &clock), TAG, "set I2S sample rate");
        output->rate = rate;
    }
    if (!output->enabled) {
        ESP_RETURN_ON_ERROR(i2s_channel_enable(output->tx), TAG, "enable I2S");
        output->enabled = true;
    }
    return ESP_OK;
}

static esp_err_t write_frames(i2s_chan_handle_t tx, const pcm_frame_t *frames, size_t count)
{
    const size_t bytes = count * sizeof(*frames);
    size_t written = 0;
    ESP_RETURN_ON_ERROR(i2s_channel_write(tx, frames, bytes, &written, I2S_WRITE_TIMEOUT_MS),
                        TAG, "write I2S samples");
    ESP_RETURN_ON_FALSE(written == bytes, ESP_FAIL, TAG, "short I2S write");
    return ESP_OK;
}

static esp_err_t write_voice_frames(i2s_chan_handle_t tx, const pcm_frame_t *frames, size_t count)
{
    if (read_bt_stream().rate) {
        return ESP_ERR_INVALID_STATE;
    }
    return write_frames(tx, frames, count);
}

static esp_err_t play_clip(i2s_chan_handle_t tx, const char *name)
{
    char path[32];
    const int length = snprintf(path, sizeof(path), "/voice/%s.pcm", name);
    ESP_RETURN_ON_FALSE(length > 0 && (size_t)length < sizeof(path), ESP_ERR_INVALID_ARG,
                        TAG, "invalid voice filename");
    FILE *file = fopen(path, "rb");
    ESP_RETURN_ON_FALSE(file, ESP_ERR_NOT_FOUND, TAG, "cannot open %s", path);

    int16_t mono[PCM_BLOCK_FRAMES];
    pcm_frame_t frames[PCM_BLOCK_FRAMES];
    esp_err_t ret = ESP_OK;
    size_t count;
    while ((count = fread(mono, sizeof(mono[0]), PCM_BLOCK_FRAMES, file)) != 0) {
        const int volume = atomic_load_explicit(&volume_percent, memory_order_relaxed);
        for (size_t i = 0; i < count; ++i) {
            const int16_t sample = (int32_t)mono[i] * volume / IIS_AUDIO_VOLUME_MAX;
            frames[i] = (pcm_frame_t){.left = sample, .right = sample};
        }
        ESP_GOTO_ON_ERROR(write_voice_frames(tx, frames, count), done, TAG, "play %s", path);
    }
    ESP_GOTO_ON_FALSE(!ferror(file), ESP_FAIL, done, TAG, "read %s", path);

done:
    fclose(file);
    return ret;
}

static esp_err_t play_gap(i2s_chan_handle_t tx)
{
    const pcm_frame_t silence[PCM_BLOCK_FRAMES] = {0};
    for (int elapsed_ms = 0; elapsed_ms < PHRASE_GAP_MS; elapsed_ms += PCM_BLOCK_MS) {
        ESP_RETURN_ON_ERROR(write_voice_frames(tx, silence, PCM_BLOCK_FRAMES), TAG, "send phrase gap");
    }
    return ESP_OK;
}

static const char *const digits[] = {
    "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
};

static esp_err_t say_integer(i2s_chan_handle_t tx, unsigned value)
{
    static const struct {
        unsigned place;
        const char *name;
    } places[] = {{10000, "ten_thousand"}, {1000, "thousand"}, {100, "hundred"}, {10, "ten"}, {1, NULL}};

    if (value == 0) {
        return play_clip(tx, digits[0]);
    }
    if (value >= 100000) {
        return ESP_ERR_INVALID_ARG;
    }
    bool started = false;
    bool zero_pending = false;
    for (size_t i = 0; i < sizeof(places) / sizeof(places[0]); ++i) {
        const unsigned place = places[i].place;
        const unsigned digit = value / place;
        value %= place;
        if (digit == 0) {
            zero_pending = started && value != 0;
            continue;
        }
        if (zero_pending) {
            ESP_RETURN_ON_ERROR(play_clip(tx, "zero"), TAG, "say zero");
        }
        // Ten through nineteen start with 十 without a leading 一.
        if (started || place != 10 || digit != 1) {
            ESP_RETURN_ON_ERROR(play_clip(tx, digits[digit]), TAG, "say digit");
        }
        if (places[i].name) {
            ESP_RETURN_ON_ERROR(play_clip(tx, places[i].name), TAG, "say place");
        }
        started = true;
        zero_pending = false;
    }
    return ESP_OK;
}

static esp_err_t say_decimal(i2s_chan_handle_t tx, int tenths)
{
    if (tenths < 0) {
        ESP_RETURN_ON_ERROR(play_clip(tx, "negative"), TAG, "say negative");
    }
    const unsigned magnitude = (unsigned)(tenths < 0 ? -tenths : tenths);
    ESP_RETURN_ON_ERROR(say_integer(tx, magnitude / 10), TAG, "say whole part");
    ESP_RETURN_ON_ERROR(play_clip(tx, "point"), TAG, "say decimal point");
    return play_clip(tx, digits[magnitude % 10]);
}

static esp_err_t speak_environment(i2s_chan_handle_t tx, const iis_voice_sample_t *sample)
{
    if (sample->aht20_valid) {
        ESP_RETURN_ON_ERROR(play_clip(tx, "temperature"), TAG, "say temperature");
        ESP_RETURN_ON_ERROR(say_decimal(tx, lround(sample->temperature_c * 10)), TAG, "say temperature value");
        ESP_RETURN_ON_ERROR(play_clip(tx, "celsius"), TAG, "say degrees Celsius");
        ESP_RETURN_ON_ERROR(play_gap(tx), TAG, "pause after temperature");

        ESP_RETURN_ON_ERROR(play_clip(tx, "humidity"), TAG, "say humidity");
        ESP_RETURN_ON_ERROR(play_clip(tx, "percent"), TAG, "say percent");
        ESP_RETURN_ON_ERROR(say_decimal(tx, lround(sample->humidity_pct * 10)), TAG, "say humidity value");
    }
    if (sample->bh1750_valid) {
        if (sample->aht20_valid) {
            ESP_RETURN_ON_ERROR(play_gap(tx), TAG, "pause after humidity");
        }
        ESP_RETURN_ON_ERROR(play_clip(tx, "illuminance"), TAG, "say illuminance");
        ESP_RETURN_ON_ERROR(say_integer(tx, lround(sample->illuminance_lx)), TAG, "say illuminance value");
        ESP_RETURN_ON_ERROR(play_clip(tx, "lux"), TAG, "say lux");
    }
    return ESP_OK;
}

static esp_err_t play_bt_packet(audio_output_t *output, const bt_packet_t *packet, size_t size,
                                const bt_stream_t *stream)
{
    const size_t frame_size = stream->channels * sizeof(int16_t);
    const uint8_t *pcm = packet->pcm;
    size_t remaining = (size - sizeof(*packet)) / frame_size;
    pcm_frame_t frames[PCM_BLOCK_FRAMES];

    ESP_RETURN_ON_ERROR(select_output_rate(output, stream->rate), TAG, "configure Bluetooth audio clock");
    while (remaining && read_bt_stream().generation == stream->generation) {
        const size_t count = remaining < PCM_BLOCK_FRAMES ? remaining : PCM_BLOCK_FRAMES;
        const int volume = iis_audio_get_volume();
        for (size_t i = 0; i < count; ++i, pcm += frame_size) {
            int16_t left, right;
            memcpy(&left, pcm, sizeof(left));
            if (stream->channels == 2) {
                memcpy(&right, pcm + sizeof(left), sizeof(right));
            } else {
                right = left;
            }
            // Mix both channels for the board's single MAX98357A output.
            const int16_t mixed = ((int32_t)left + right) * volume / (2 * IIS_AUDIO_VOLUME_MAX);
            frames[i] = (pcm_frame_t){.left = mixed, .right = mixed};
        }
        ESP_RETURN_ON_ERROR(write_frames(output->tx, frames, count), TAG, "play Bluetooth audio");
        atomic_fetch_add_explicit(&bt_frames_written, count, memory_order_relaxed);
        remaining -= count;
    }
    return ESP_OK;
}

static void audio_task(void *arg)
{
    audio_output_t output = {.tx = arg, .rate = VOICE_RATE_HZ, .enabled = true};
    uint32_t logged_generation = 0;
    uint32_t playback_generation = 0;
    TickType_t prefill_start = 0;
    bool prefilling = false;
    while (true) {
        const bt_stream_t stream = read_bt_stream();
        if (stream.generation != playback_generation) {
            playback_generation = stream.generation;
            prefilling = stream.rate != 0;
            prefill_start = xTaskGetTickCount();
        }
        if (prefilling) {
            UBaseType_t packets_ready;
            vRingbufferGetInfo(bt_buffer, NULL, NULL, NULL, NULL, &packets_ready);
            const TickType_t elapsed = xTaskGetTickCount() - prefill_start;
            const TickType_t limit = pdMS_TO_TICKS(BT_PREFILL_WAIT_MS);
            if (packets_ready < BT_PREFILL_PACKETS && elapsed < limit) {
                ulTaskNotifyTake(pdTRUE, limit - elapsed);
                continue;
            }
            prefilling = false;
        }
        size_t size;
        bt_packet_t *packet = xRingbufferReceive(bt_buffer, &size, 0);
        if (packet) {
            if (stream.rate && packet->generation == stream.generation) {
                const unsigned before = atomic_load_explicit(&bt_frames_written, memory_order_relaxed);
                if (play_bt_packet(&output, packet, size, &stream) == ESP_OK && logged_generation != stream.generation &&
                    before != atomic_load_explicit(&bt_frames_written, memory_order_relaxed)) {
                    logged_generation = stream.generation;
                    ESP_LOGI(TAG, "Bluetooth PCM reached I2S1 at %u Hz, volume %d%%", stream.rate, iis_audio_get_volume());
                }
            }
            vRingbufferReturnItem(bt_buffer, packet);
            continue;
        }
        iis_voice_sample_t request;
        if (!stream.rate && xQueueReceive(requests, &request, 0) == pdTRUE) {
            ESP_LOGI(TAG, "Speaking environment readings");
            esp_err_t err = select_output_rate(&output, VOICE_RATE_HZ);
            if (err == ESP_OK) {
                err = speak_environment(output.tx, &request);
            }
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Voice playback ended (%s)", esp_err_to_name(err));
            }
            continue;
        }
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

esp_err_t iis_voice_start(void)
{
    if (requests) {
        return ESP_ERR_INVALID_STATE;
    }

    const esp_vfs_spiffs_conf_t storage_config = {
        .base_path = "/voice",
        .partition_label = "voice",
        .max_files = 2,
        .format_if_mount_failed = false,
    };
    const esp_err_t storage_status = esp_vfs_spiffs_register(&storage_config);
    voice_available = storage_status == ESP_OK;
    if (!voice_available) {
        ESP_LOGW(TAG, "Offline speech unavailable: %s", esp_err_to_name(storage_status));
    }

    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    channel_config.dma_frame_num = PCM_BLOCK_FRAMES;
    channel_config.auto_clear_after_cb = true;
    const i2s_std_config_t standard_config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(VOICE_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = GPIO_NUM_14,
            .ws = GPIO_NUM_13,
            .dout = GPIO_NUM_19,
            .din = I2S_GPIO_UNUSED,
        },
    };

    esp_err_t ret;
    i2s_chan_handle_t tx = NULL;
    bool enabled = false;
    requests = xQueueCreate(1, sizeof(iis_voice_sample_t));
    ESP_GOTO_ON_FALSE(requests, ESP_ERR_NO_MEM, failed, TAG, "create voice queue");
    bt_buffer = xRingbufferCreate(BT_BUFFER_BYTES, RINGBUF_TYPE_NOSPLIT);
    ESP_GOTO_ON_FALSE(bt_buffer, ESP_ERR_NO_MEM, failed, TAG, "create Bluetooth PCM buffer");
    ESP_GOTO_ON_ERROR(i2s_new_channel(&channel_config, &tx, NULL), failed, TAG, "allocate I2S1 TX");
    ESP_GOTO_ON_ERROR(i2s_channel_init_std_mode(tx, &standard_config), failed, TAG, "configure speech I2S");
    ESP_GOTO_ON_ERROR(i2s_channel_enable(tx), failed, TAG, "start I2S1 clocks");
    enabled = true;
    ESP_GOTO_ON_FALSE(xTaskCreate(audio_task, "audio", 5120, tx, 5, &audio_worker) == pdPASS,
                      ESP_ERR_NO_MEM, failed, TAG, "start audio task");

    ESP_LOGI(TAG, "I2S1 audio ready");
    return ESP_OK;

failed:
    if (enabled) {
        i2s_channel_disable(tx);
    }
    if (tx) {
        i2s_del_channel(tx);
    }
    if (requests) {
        vQueueDelete(requests);
        requests = NULL;
    }
    if (bt_buffer) {
        vRingbufferDelete(bt_buffer);
        bt_buffer = NULL;
    }
    if (voice_available) {
        esp_vfs_spiffs_unregister(storage_config.partition_label);
        voice_available = false;
    }
    return ret;
}

esp_err_t iis_voice_request(const iis_voice_sample_t *sample)
{
    if (!sample) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!audio_worker || !voice_available || read_bt_stream().rate) {
        return ESP_ERR_INVALID_STATE;
    }
    iis_voice_sample_t request = *sample;
    request.aht20_valid = request.aht20_valid && request.temperature_c >= -50 && request.temperature_c <= 150 &&
                          request.humidity_pct >= 0 && request.humidity_pct <= 100;
    request.bh1750_valid = request.bh1750_valid && request.illuminance_lx >= 0 && request.illuminance_lx <= 65535;
    if (!request.aht20_valid && !request.bh1750_valid) {
        return ESP_ERR_NOT_FOUND;
    }
    if (xQueueSend(requests, &request, 0) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    xTaskNotifyGive(audio_worker);
    return ESP_OK;
}

esp_err_t iis_audio_set_volume(int percent)
{
    if (percent < 0 || percent > IIS_AUDIO_VOLUME_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    atomic_store_explicit(&volume_percent, percent, memory_order_relaxed);
    return ESP_OK;
}

int iis_audio_get_volume(void)
{
    return atomic_load_explicit(&volume_percent, memory_order_relaxed);
}

void iis_audio_step_volume(bool increase)
{
    int previous = iis_audio_get_volume();
    int next;
    do {
        next = previous + (increase ? AUDIO_VOLUME_STEP : -AUDIO_VOLUME_STEP);
        if (next < 0) {
            next = 0;
        } else if (next > IIS_AUDIO_VOLUME_MAX) {
            next = IIS_AUDIO_VOLUME_MAX;
        }
    } while (!atomic_compare_exchange_weak_explicit(&volume_percent, &previous, next,
                                                    memory_order_relaxed, memory_order_relaxed));
}
