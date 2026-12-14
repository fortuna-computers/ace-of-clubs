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

#define SLOT_BITS  24            // the width both the DAC and the amp lock to (11.2a)
#define DMA_DESCS  6
#define DMA_FRAMES 256           // 6 * 256 frames: about 35 ms buffered
#define WRITE_TIMEOUT_MS 1000
#define CHUNK      256           // frames mixed down at a time

static const char *TAG = "i2s_out";

static i2s_chan_handle_t tx;
static SemaphoreHandle_t lock;
static bool ready;
static bool speaker;
static i2s_out_stats_t stats = { .slot_bits = SLOT_BITS, .rate = I2S_OUT_RATE };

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
    cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_24BIT;
    cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_384;   // 24-bit slots need a multiple of 3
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
    i2s_out_speaker(true);
    ESP_LOGI(TAG, "%d Hz, 16-bit data in %d-bit slots, mono; BCK %d, LRCK %d, DIN %d, amp CTRL %d",
             I2S_OUT_RATE, SLOT_BITS, PIN_BCK, PIN_WS, PIN_DOUT, PIN_AMP);
    return ESP_OK;

fail:
    i2s_del_channel(tx);
    tx = NULL;
    return err;
}

esp_err_t i2s_out_write(const int16_t *frames, size_t nframes)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    if (nframes == 0)
        return ESP_OK;
    if (!frames)
        return ESP_ERR_INVALID_ARG;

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
    if (!ready)
        return;
    gpio_set_level(PIN_AMP, on);
    speaker = on;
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
