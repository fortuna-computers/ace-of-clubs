#include "kshell_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drivers/i2s_out.h"
#include "kshell_con.h"

#define AMPLITUDE 2000          // about -24 dBFS: quiet on headphones
#define BLOCK     512           // frames per write

static void show_state(void)
{
    i2s_out_stats_t s;
    i2s_out_stats(&s);
    kshell_print("rate %u, slot %u, frames %llu, timeouts %u, speaker %s\n",
                 (unsigned)s.rate, (unsigned)s.slot_bits, (unsigned long long)s.frames,
                 (unsigned)s.timeouts, i2s_out_speaker_on() ? "on" : "off");
}

// Parse a decimal number in [lo, hi]; false when text is not one.
static bool parse_range(const char *text, long lo, long hi, long *value)
{
    char *end;
    long v = strtol(text, &end, 10);
    if (*text == '\0' || *end != '\0' || v < lo || v > hi)
        return false;
    *value = v;
    return true;
}

static void tone(long hz, long ms)
{
    static int16_t buf[BLOCK * 2];
    unsigned total = (unsigned)(I2S_OUT_RATE * ms / 1000), done = 0;
    uint32_t phase = 0;   // counts up to the rate: a phase accumulator, so the pitch is exact
    while (done < total) {
        unsigned n = total - done < BLOCK ? total - done : BLOCK;
        for (unsigned i = 0; i < n; i++) {
            int16_t v = phase < I2S_OUT_RATE / 2 ? AMPLITUDE : -AMPLITUDE;
            phase += (uint32_t)hz;
            if (phase >= I2S_OUT_RATE) phase -= I2S_OUT_RATE;
            buf[2 * i] = buf[2 * i + 1] = v;
        }
        esp_err_t err = i2s_out_write(buf, n);
        if (err != ESP_OK) {
            kshell_print("audio: write failed after %u frames: %s\n", done, esp_err_to_name(err));
            return;
        }
        done += n;
        if (kshell_interrupted())
            break;
    }
    kshell_print("audio: %u frames written\n", done);
}

void kshell_cmd_audio(int argc, char **argv)
{
    i2s_out_stats_t s;
    i2s_out_stats(&s);
    if (s.rate == 0) {
        kshell_print("audio: output not set up (see the debug console)\n");
        return;
    }
    long hz, ms;
    if (argc == 1) {
        show_state();
    } else if (strcmp(argv[1], "tone") == 0 && argc == 4
               && parse_range(argv[2], 20, 20000, &hz) && parse_range(argv[3], 1, 10000, &ms)) {
        tone(hz, ms);
    } else if (strcmp(argv[1], "speaker") == 0 && argc == 3 && strcmp(argv[2], "on") == 0) {
        i2s_out_speaker(true);
        kshell_print("speaker on\n");
    } else if (strcmp(argv[1], "speaker") == 0 && argc == 3 && strcmp(argv[2], "off") == 0) {
        i2s_out_speaker(false);
        kshell_print("speaker off\n");
    } else {
        kshell_print("usage: audio [tone HZ MS | speaker on|off]   (HZ 20..20000, MS 1..10000)\n");
    }
}
