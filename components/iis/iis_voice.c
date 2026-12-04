/* SPDX-License-Identifier: CC0-1.0 */

#include "iis_voice.h"

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>

#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define VOICE_RATE_HZ 16000
#define PCM_BLOCK_MS 10
#define PCM_BLOCK_FRAMES (VOICE_RATE_HZ * PCM_BLOCK_MS / 1000)
#define AUDIO_VOLUME_STEP 5
#define PHRASE_GAP_MS 200
#define I2S_WRITE_TIMEOUT_MS 100

typedef struct {
    int16_t left;
    int16_t right;
} pcm_frame_t;

typedef enum {
    PLAY_ANNOUNCEMENT,
    PLAY_MUSIC,
} audio_request_kind_t;

typedef struct {
    audio_request_kind_t kind;
    iis_voice_sample_t sample;
} audio_request_t;

static const char *const TAG = "iis_voice";
static QueueHandle_t requests;
static atomic_int volume_percent = 25;

static esp_err_t write_frames(i2s_chan_handle_t tx, const pcm_frame_t *frames, size_t count)
{
    const size_t bytes = count * sizeof(*frames);
    size_t written = 0;
    ESP_RETURN_ON_ERROR(i2s_channel_write(tx, frames, bytes, &written, I2S_WRITE_TIMEOUT_MS),
                        TAG, "write I2S samples");
    ESP_RETURN_ON_FALSE(written == bytes, ESP_FAIL, TAG, "short I2S write");
    return ESP_OK;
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
        ESP_GOTO_ON_ERROR(write_frames(tx, frames, count), done, TAG, "play %s", path);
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
        ESP_RETURN_ON_ERROR(write_frames(tx, silence, PCM_BLOCK_FRAMES), TAG, "send phrase gap");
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

static void voice_task(void *arg)
{
    i2s_chan_handle_t tx = arg;
    while (true) {
        audio_request_t request;
        if (xQueueReceive(requests, &request, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        esp_err_t ret;
        if (request.kind == PLAY_MUSIC) {
            ESP_LOGI(TAG, "Playing music");
            ret = play_clip(tx, "music");
        } else {
            ESP_LOGI(TAG, "Speaking environment readings");
            ret = speak_environment(tx, &request.sample);
        }
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Audio playback failed (%s)", esp_err_to_name(ret));
        }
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
        .max_files = 1,
        .format_if_mount_failed = false,
    };
    ESP_RETURN_ON_ERROR(esp_vfs_spiffs_register(&storage_config), TAG, "mount voice partition");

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
    requests = xQueueCreate(1, sizeof(audio_request_t));
    ESP_GOTO_ON_FALSE(requests, ESP_ERR_NO_MEM, failed, TAG, "create voice queue");
    ESP_GOTO_ON_ERROR(i2s_new_channel(&channel_config, &tx, NULL), failed, TAG, "allocate I2S1 TX");
    ESP_GOTO_ON_ERROR(i2s_channel_init_std_mode(tx, &standard_config), failed, TAG, "configure speech I2S");
    ESP_GOTO_ON_ERROR(i2s_channel_enable(tx), failed, TAG, "start I2S1 clocks");
    enabled = true;
    ESP_GOTO_ON_FALSE(xTaskCreate(voice_task, "voice", 5120, tx, 5, NULL) == pdPASS,
                      ESP_ERR_NO_MEM, failed, TAG, "start voice task");

    ESP_LOGI(TAG, "Offline audio ready on I2S1; send speak or music");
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
    esp_vfs_spiffs_unregister(storage_config.partition_label);
    return ret;
}

esp_err_t iis_voice_request(const iis_voice_sample_t *sample)
{
    if (!sample) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!requests) {
        return ESP_ERR_INVALID_STATE;
    }
    iis_voice_sample_t request = *sample;
    request.aht20_valid = request.aht20_valid && request.temperature_c >= -50 && request.temperature_c <= 150 &&
                          request.humidity_pct >= 0 && request.humidity_pct <= 100;
    request.bh1750_valid = request.bh1750_valid && request.illuminance_lx >= 0 && request.illuminance_lx <= 65535;
    if (!request.aht20_valid && !request.bh1750_valid) {
        return ESP_ERR_NOT_FOUND;
    }
    const audio_request_t audio = {.kind = PLAY_ANNOUNCEMENT, .sample = request};
    return xQueueSend(requests, &audio, 0) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t iis_music_request(void)
{
    if (!requests) {
        return ESP_ERR_INVALID_STATE;
    }
    const audio_request_t audio = {.kind = PLAY_MUSIC};
    return xQueueSend(requests, &audio, 0) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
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
