/* SPDX-License-Identifier: CC0-1.0 */

#include "iis_audio_test.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_log.h"

#define SAMPLE_RATE_HZ 48000
#define PCM_BLOCK_MS 5
#define PCM_BLOCK_FRAMES (SAMPLE_RATE_HZ * PCM_BLOCK_MS / 1000)
#define PCM_PEAK 4096
#define I2S_WRITE_TIMEOUT_MS 100
#define LOW_TONE_HZ 400
#define HIGH_TONE_HZ 800
#define TONE_MS 300
#define TONE_GAP_MS 150
#define REPEAT_GAP_MS 750

typedef struct {
    int16_t left;
    int16_t right;
} pcm_frame_t;

static const char *const TAG = "iis_audio_test";

static esp_err_t write_block(i2s_chan_handle_t tx, const pcm_frame_t *frames)
{
    const size_t byte_count = PCM_BLOCK_FRAMES * sizeof(*frames);
    size_t written = 0;
    ESP_RETURN_ON_ERROR(i2s_channel_write(tx, frames, byte_count, &written, I2S_WRITE_TIMEOUT_MS),
                        TAG, "write I2S samples");
    ESP_RETURN_ON_FALSE(written == byte_count, ESP_FAIL, TAG,
                        "short I2S write: %zu of %zu bytes", written, byte_count);
    return ESP_OK;
}

static esp_err_t play_tone(i2s_chan_handle_t tx, pcm_frame_t *frames, unsigned frequency_hz)
{
    const float radians_per_frame = 6.28318530718f * frequency_hz / SAMPLE_RATE_HZ;
    int16_t wave[PCM_BLOCK_FRAMES];

    // Both test pitches have a whole number of cycles in one 5 ms block.
    for (int frame = 0; frame < PCM_BLOCK_FRAMES; ++frame) {
        wave[frame] = (int16_t)(PCM_PEAK * sinf(radians_per_frame * frame));
    }

    for (int elapsed_ms = 0; elapsed_ms < TONE_MS; elapsed_ms += PCM_BLOCK_MS) {
        for (int frame = 0; frame < PCM_BLOCK_FRAMES; ++frame) {
            int sample = wave[frame];
            // Ramp the first and last blocks to keep the transitions quiet.
            if (elapsed_ms == 0) {
                sample = sample * frame / (PCM_BLOCK_FRAMES - 1);
            } else if (elapsed_ms == TONE_MS - PCM_BLOCK_MS) {
                sample = sample * (PCM_BLOCK_FRAMES - 1 - frame) / (PCM_BLOCK_FRAMES - 1);
            }
            frames[frame] = (pcm_frame_t){.left = (int16_t)sample, .right = (int16_t)sample};
        }
        ESP_RETURN_ON_ERROR(write_block(tx, frames), TAG, "play %u Hz tone", frequency_hz);
    }
    return ESP_OK;
}

static esp_err_t play_silence(i2s_chan_handle_t tx, pcm_frame_t *frames, int duration_ms)
{
    memset(frames, 0, PCM_BLOCK_FRAMES * sizeof(*frames));
    for (int elapsed_ms = 0; elapsed_ms < duration_ms; elapsed_ms += PCM_BLOCK_MS) {
        ESP_RETURN_ON_ERROR(write_block(tx, frames), TAG, "send silence");
    }
    return ESP_OK;
}

void iis_run_audio_test(void)
{
    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    channel_config.dma_frame_num = PCM_BLOCK_FRAMES;
    channel_config.auto_clear_after_cb = true;

    const i2s_std_config_t standard_config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE_HZ),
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
    pcm_frame_t frames[PCM_BLOCK_FRAMES];

    ESP_GOTO_ON_ERROR(i2s_new_channel(&channel_config, &tx, NULL), done, TAG, "allocate I2S TX");
    ESP_GOTO_ON_ERROR(i2s_channel_init_std_mode(tx, &standard_config), done, TAG, "configure Philips I2S");
    ESP_GOTO_ON_ERROR(i2s_channel_enable(tx), done, TAG, "start I2S clocks");
    enabled = true;

    ESP_LOGI(TAG, "I2S ready: 48 kHz, 16-bit, BCLK GPIO14, LRCLK GPIO13, DIN GPIO19");
    ESP_GOTO_ON_ERROR(play_silence(tx, frames, TONE_GAP_MS), done, TAG, "send startup silence");
    while (true) {
        ESP_LOGI(TAG, "playing %u Hz then %u Hz", (unsigned)LOW_TONE_HZ, (unsigned)HIGH_TONE_HZ);
        ESP_GOTO_ON_ERROR(play_tone(tx, frames, LOW_TONE_HZ), done, TAG, "play low tone");
        ESP_GOTO_ON_ERROR(play_silence(tx, frames, TONE_GAP_MS), done, TAG, "send tone gap");
        ESP_GOTO_ON_ERROR(play_tone(tx, frames, HIGH_TONE_HZ), done, TAG, "play high tone");
        ESP_GOTO_ON_ERROR(play_silence(tx, frames, REPEAT_GAP_MS), done, TAG, "send repeat gap");
    }

done:
    ESP_LOGE(TAG, "Audio test stopped: %s", esp_err_to_name(ret));
    if (enabled) {
        i2s_channel_disable(tx);
    }
    if (tx) {
        i2s_del_channel(tx);
    }
}
