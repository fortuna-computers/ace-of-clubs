#include "drivers/i2s_out.h"

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define PIN_BCK    GPIO_NUM_40
#define PIN_WS     GPIO_NUM_41
#define PIN_DOUT   GPIO_NUM_42
#define PIN_AMP    GPIO_NUM_2    // the amplifier's CTRL: high = speaker on

// Slot width per output (16.39b): the NS4168 amp is clean at 16-bit slots and silent
// at 32; the PCM5102 DAC is clean only at 32. The data is 16-bit Philips in both.
#define SLOT_BITS_SPEAKER    16
#define SLOT_BITS_HEADPHONES 32
#define DMA_DESCS  6
#define DMA_FRAMES 256           // 6 * 256 frames: about 35 ms buffered
#define WRITE_TIMEOUT_MS 1000
#define CHUNK      256           // frames mixed down at a time

static const char *TAG = "i2s_out";

static i2s_chan_handle_t tx;
static SemaphoreHandle_t lock;
static bool ready;
static bool speaker;
static i2s_out_stats_t stats = { .slot_bits = SLOT_BITS_SPEAKER, .rate = I2S_OUT_RATE,
                                 .data_bits = 16, .fmt = I2S_OUT_PHILIPS };

esp_err_t i2s_out_init(void)
{
    if (ready)
        return ESP_OK;
    if (!lock) {
        lock = xSemaphoreCreateMutex();
        if (!lock)
            return ESP_ERR_NO_MEM;
    }

    gpio_config_t amp = { .pin_bit_mask = 1ULL << PIN_AMP, .mode = GPIO_MODE_OUTPUT };
    esp_err_t err = gpio_config(&amp);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config: %s", esp_err_to_name(err));
        return err;
    }

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = DMA_DESCS;
    chan_cfg.dma_frame_num = DMA_FRAMES;
    chan_cfg.auto_clear = true;   // the DMA sends zeros when nobody writes
    err = i2s_new_channel(&chan_cfg, &tx, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel: %s", esp_err_to_name(err));
        return err;
    }

    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(I2S_OUT_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED, .bclk = PIN_BCK, .ws = PIN_WS,
            .dout = PIN_DOUT, .din = I2S_GPIO_UNUSED,
        },
    };
    cfg.slot_cfg.slot_bit_width = (i2s_slot_bit_width_t)SLOT_BITS_SPEAKER;
    cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_384;   // works for 16- and 32-bit slots
    err = i2s_channel_init_std_mode(tx, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_init_std_mode: %s", esp_err_to_name(err));
        goto fail;
    }
    err = i2s_channel_enable(tx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_enable: %s", esp_err_to_name(err));
        goto fail;
    }

    ready = true;
    gpio_set_level(PIN_AMP, 1);   // the speaker format is already set; the mixer applies the saved setting
    speaker = true;
    ESP_LOGI(TAG, "%d Hz, 16-bit data in %d-bit slots, mono; BCK %d, LRCK %d, DIN %d, amp CTRL %d",
             I2S_OUT_RATE, SLOT_BITS_SPEAKER, PIN_BCK, PIN_WS, PIN_DOUT, PIN_AMP);
    return ESP_OK;

fail:
    i2s_del_channel(tx);
    tx = NULL;
    return err;
}

// Whether the data is the 16-bit Philips the mixer's frames need (the slot width is not the writer's business).
static bool is_mixer_format(void)
{
    return stats.data_bits == 16 && stats.fmt == I2S_OUT_PHILIPS;
}

static int slot_bits_for(bool speaker_on)
{
    return speaker_on ? SLOT_BITS_SPEAKER : SLOT_BITS_HEADPHONES;
}

esp_err_t i2s_out_write(const int16_t *frames, size_t nframes)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if (nframes == 0)
        return ESP_OK;
    if (!frames)
        return ESP_ERR_INVALID_ARG;
    if (!is_mixer_format())
        return ESP_ERR_INVALID_STATE;

    static int16_t mono[CHUNK * 2];   // under the lock
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    while (nframes > 0 && err == ESP_OK) {
        size_t n = nframes < CHUNK ? nframes : CHUNK;
        for (size_t i = 0; i < n; i++) {
            int16_t m = (int16_t)(((int)frames[2 * i] + frames[2 * i + 1]) / 2);
            mono[2 * i] = mono[2 * i + 1] = m;
        }
        size_t written = 0;
        err = i2s_channel_write(tx, mono, n * 4, &written, WRITE_TIMEOUT_MS);
        stats.frames += written / 4;
        if (err == ESP_ERR_TIMEOUT) {
            stats.timeouts++;
            ESP_LOGE(TAG, "i2s_channel_write: timeout after %d ms", WRITE_TIMEOUT_MS);
        } else if (err != ESP_OK) {
            ESP_LOGE(TAG, "i2s_channel_write: %s", esp_err_to_name(err));
        }
        frames += 2 * n;
        nframes -= n;
    }
    xSemaphoreGive(lock);
    return err;
}

void i2s_out_speaker(bool on)
{
    if (!ready || on == speaker)
        return;
    // The amp never sees the wrong format: CTRL low before the format leaves 16-bit
    // slots, CTRL high after it is back.
    if (on) {
        if (i2s_out_set_format(slot_bits_for(true), 16, I2S_OUT_PHILIPS) != ESP_OK)
            return;   // logged; the old setting stays
        gpio_set_level(PIN_AMP, 1);
    } else {
        gpio_set_level(PIN_AMP, 0);
        if (i2s_out_set_format(slot_bits_for(false), 16, I2S_OUT_PHILIPS) != ESP_OK) {
            gpio_set_level(PIN_AMP, 1);
            return;
        }
    }
    speaker = on;
}

esp_err_t i2s_out_restore_format(void)
{
    return i2s_out_set_format(slot_bits_for(speaker), 16, I2S_OUT_PHILIPS);
}

bool i2s_out_speaker_on(void)
{
    return ready && speaker;
}

void i2s_out_stats(i2s_out_stats_t *out)
{
    if (!out)
        return;
    if (!ready) {
        *out = (i2s_out_stats_t){ 0 };
        return;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = stats;
    xSemaphoreGive(lock);
}

esp_err_t i2s_out_set_format(int slot_bits, int data_bits, i2s_out_fmt_t fmt)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if ((slot_bits != 16 && slot_bits != 24 && slot_bits != 32)
        || (data_bits != 16 && data_bits != 24 && data_bits != 32) || data_bits > slot_bits
        || (fmt != I2S_OUT_PHILIPS && fmt != I2S_OUT_MSB && fmt != I2S_OUT_PCM))
        return ESP_ERR_INVALID_ARG;

    i2s_data_bit_width_t dw = (i2s_data_bit_width_t)data_bits;
    i2s_std_slot_config_t slot =
        fmt == I2S_OUT_MSB ? (i2s_std_slot_config_t)I2S_STD_MSB_SLOT_DEFAULT_CONFIG(dw, I2S_SLOT_MODE_STEREO)
      : fmt == I2S_OUT_PCM ? (i2s_std_slot_config_t)I2S_STD_PCM_SLOT_DEFAULT_CONFIG(dw, I2S_SLOT_MODE_STEREO)
      : (i2s_std_slot_config_t)I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(dw, I2S_SLOT_MODE_STEREO);
    slot.slot_bit_width = (i2s_slot_bit_width_t)slot_bits;
    i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG(I2S_OUT_RATE);
    clk.mclk_multiple = I2S_MCLK_MULTIPLE_384;   // fits every width: a multiple of 3 (24-bit) and of 2 x slot_bits

    xSemaphoreTake(lock, portMAX_DELAY);
    esp_err_t err = i2s_channel_disable(tx);
    if (err == ESP_OK)
        err = i2s_channel_reconfig_std_clock(tx, &clk);
    if (err == ESP_OK)
        err = i2s_channel_reconfig_std_slot(tx, &slot);
    esp_err_t en = i2s_channel_enable(tx);   // always try to get the clocks back
    if (err == ESP_OK)
        err = en;
    if (err == ESP_OK) {
        stats.slot_bits = slot_bits;
        stats.data_bits = data_bits;
        stats.fmt = fmt;
    } else {
        ESP_LOGE(TAG, "set_format %d/%d/%d: %s", slot_bits, data_bits, (int)fmt, esp_err_to_name(err));
    }
    xSemaphoreGive(lock);
    return err;
}

esp_err_t i2s_out_write_raw(const void *buf, size_t nframes)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if (nframes == 0)
        return ESP_OK;
    if (!buf)
        return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(lock, portMAX_DELAY);
    size_t frame_bytes = 2 * (stats.data_bits / 8);   // the S3 DMA packs 24-bit samples in 3 bytes
    size_t written = 0;
    esp_err_t err = i2s_channel_write(tx, buf, nframes * frame_bytes, &written, WRITE_TIMEOUT_MS);
    stats.frames += written / frame_bytes;
    if (err == ESP_ERR_TIMEOUT)
        stats.timeouts++;
    if (err != ESP_OK)
        ESP_LOGE(TAG, "i2s_channel_write_raw: %s", esp_err_to_name(err));
    xSemaphoreGive(lock);
    return err;
}
