// Temporary smoke test for the I2S audio kit (11.2a): 3 s of a 440 Hz square
// wave. Removed when the driver (11.2b) lands.
#include <stdint.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_err.h"
#include "kshell_con.h"
#include "kshell_test.h"

#define PIN_BCK   GPIO_NUM_40
#define PIN_WS    GPIO_NUM_41
#define PIN_DOUT  GPIO_NUM_42
#define PIN_AMP   GPIO_NUM_2    // amp CTRL: high = speaker on

#define RATE      44100
#define FREQ      440
#define AMPLITUDE 2000          // about -24 dBFS
#define SECONDS   3
#define BLOCK     512           // frames per write

static void usage(void)
{
    kshell_print("usage: tone [both|left|right] [16|24|32] [msb]\n");
}

void kshell_test_tone(int argc, char **argv)
{
    bool left = true, right = true;
    int slot = 32;
    bool msb = false;
    const char *mode = "both";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "both") == 0) { left = right = true; mode = "both"; }
        else if (strcmp(argv[i], "left") == 0) { left = true; right = false; mode = "left"; }
        else if (strcmp(argv[i], "right") == 0) { left = false; right = true; mode = "right"; }
        else if (strcmp(argv[i], "16") == 0) slot = 16;
        else if (strcmp(argv[i], "24") == 0) slot = 24;
        else if (strcmp(argv[i], "32") == 0) slot = 32;
        else if (strcmp(argv[i], "msb") == 0) msb = true;
        else { usage(); return; }
    }

    gpio_config_t amp = {
        .pin_bit_mask = 1ULL << PIN_AMP,
        .mode = GPIO_MODE_OUTPUT,
    };
    esp_err_t err = gpio_config(&amp);
    if (err != ESP_OK) {
        kshell_print("tone: gpio_config: %s\n", esp_err_to_name(err));
        return;
    }
    gpio_set_level(PIN_AMP, 1);

    i2s_chan_handle_t tx = NULL;
    const char *failed = NULL;
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    err = i2s_new_channel(&chan_cfg, &tx, NULL);
    if (err != ESP_OK) { failed = "i2s_new_channel"; goto out; }

    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = msb ? (i2s_std_slot_config_t)I2S_STD_MSB_SLOT_DEFAULT_CONFIG(
                              I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)
                        : (i2s_std_slot_config_t)I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                              I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_BCK,
            .ws = PIN_WS,
            .dout = PIN_DOUT,
            .din = I2S_GPIO_UNUSED,
        },
    };
    cfg.slot_cfg.slot_bit_width = slot == 32 ? I2S_SLOT_BIT_WIDTH_32BIT
                                : slot == 24 ? I2S_SLOT_BIT_WIDTH_24BIT
                                             : I2S_SLOT_BIT_WIDTH_16BIT;
    if (slot == 24) cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_384;   // 24-bit slots need a multiple of 3
    err = i2s_channel_init_std_mode(tx, &cfg);
    if (err != ESP_OK) { failed = "i2s_channel_init_std_mode"; goto out; }
    err = i2s_channel_enable(tx);
    if (err != ESP_OK) { failed = "i2s_channel_enable"; goto out; }

    static int16_t buf[BLOCK * 2];
    uint32_t phase = 0;                 // counts up to RATE: a phase accumulator, so 440 Hz exact
    unsigned total = RATE * SECONDS, done = 0;
    while (done < total) {
        unsigned n = total - done < BLOCK ? total - done : BLOCK;
        for (unsigned i = 0; i < n; i++) {
            int16_t v = phase < RATE / 2 ? AMPLITUDE : -AMPLITUDE;
            phase += FREQ;
            if (phase >= RATE) phase -= RATE;
            buf[2 * i] = left ? v : 0;
            buf[2 * i + 1] = right ? v : 0;
        }
        size_t written = 0;
        err = i2s_channel_write(tx, buf, n * 4, &written, 1000);
        if (err != ESP_OK) { failed = "i2s_channel_write"; goto out; }
        done += n;
        if (kshell_interrupted()) break;
    }
    i2s_channel_disable(tx);
    kshell_print("tone: %u frames, slot %d, %s%s\n", done, slot, mode, msb ? ", msb" : "");

out:
    if (failed) kshell_print("tone: %s: %s\n", failed, esp_err_to_name(err));
    if (tx) i2s_del_channel(tx);
    gpio_set_level(PIN_AMP, 0);
}
