#include "kshell_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "audio/audio_test.h"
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
    audio_stats_t m;
    audio_stats(&m);
    kshell_print("mixer %s, volume %d, blocks %llu, limited %llu, beeps %u, saves %u, save failures %u\n",
                 m.running ? "running" : "idle", m.volume, (unsigned long long)m.blocks,
                 (unsigned long long)m.limited, (unsigned)m.beeps, (unsigned)m.saves, (unsigned)m.save_errors);
    kshell_print("synth %d of 16 channels busy\n", synth_busy());
    kshell_print("pcm %d/%d, underruns %u\n", m.pcm_open, AUDIO_PCM_STREAMS, (unsigned)m.pcm_underruns);
}

// 0.5 s of a 440 Hz square at 22050 Hz, 8-bit mono, queued on a stream. Only the
// ring's ~186 ms fit while kshell freezes the mixer; they play after it exits.
static void pcmtest(void)
{
    enum { RATE = 22050, LEN = RATE / 2, CHUNK = 256 };
    audio_pcm_t *s;
    esp_err_t err = audio_pcm_open(RATE, 8, 1, &s);
    if (err != ESP_OK) {
        kshell_print("pcmtest: %s\n", esp_err_to_name(err));
        return;
    }
    // A small block at a time (the stack, not 11 KB of .bss); stop when the ring is full.
    uint8_t buf[CHUNK];
    size_t pos = 0;
    while (pos < LEN) {
        size_t want = LEN - pos < CHUNK ? LEN - pos : CHUNK;
        for (size_t i = 0; i < want; i++)
            buf[i] = ((pos + i) * 440 % RATE) < RATE / 2 ? 128 + 40 : 128 - 40;
        size_t n = audio_pcm_write(s, buf, want);
        pos += n;
        if (n < want)
            break;
    }
    kshell_print("pcmtest: queued %u frames, plays after kshell exits\n",
                 (unsigned)(AUDIO_PCM_FRAMES - audio_pcm_space(s)));
    audio_pcm_close(s);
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

// Writes the driver directly, not through the mixer: safe, because the mixer
// task is frozen while kshell runs.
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
    long hz, ms, v;
    if (argc == 1) {
        show_state();
    } else if (strcmp(argv[1], "tone") == 0 && argc == 4
               && parse_range(argv[2], 20, 20000, &hz) && parse_range(argv[3], 1, 10000, &ms)) {
        tone(hz, ms);
    } else if (strcmp(argv[1], "speaker") == 0 && argc == 3 && strcmp(argv[2], "on") == 0) {
        audio_set_speaker(true);
        kshell_print("speaker on\n");
    } else if (strcmp(argv[1], "speaker") == 0 && argc == 3 && strcmp(argv[2], "off") == 0) {
        audio_set_speaker(false);
        kshell_print("speaker off\n");
    } else if (strcmp(argv[1], "mixtest") == 0 && argc == 2) {
        audio_test_arm();
        kshell_print("mixtest: armed, plays 1 s after kshell exits\n");
    } else if (strcmp(argv[1], "synthtest") == 0 && argc == 2) {
        esp_err_t err = synth_demo_start();
        if (err == ESP_OK)
            kshell_print("synthtest: plays after kshell exits\n");
        else
            kshell_print("synthtest: %s\n", esp_err_to_name(err));
    } else if (strcmp(argv[1], "pcmtest") == 0 && argc == 2) {
        pcmtest();
    } else if (strcmp(argv[1], "beep") == 0 && argc == 2) {
        esp_err_t err = audio_beep();
        if (err == ESP_OK)
            kshell_print("beep: armed, plays after kshell exits\n");
        else
            kshell_print("beep: %s\n", esp_err_to_name(err));
    } else if (strcmp(argv[1], "volume") == 0 && argc == 2) {
        kshell_print("volume %d\n", audio_get_volume());
    } else if (strcmp(argv[1], "volume") == 0 && argc == 3 && parse_range(argv[2], 0, AUDIO_VOLUME_MAX, &v)) {
        esp_err_t err = audio_set_volume((int)v);
        kshell_print("volume %d\n", audio_get_volume());
        if (err != ESP_OK)
            kshell_print("volume: %s\n", esp_err_to_name(err));
    } else {
        kshell_print("usage: audio [tone HZ MS | speaker on|off | mixtest | synthtest | pcmtest | beep | volume [N]]   (HZ 20..20000, MS 1..10000, N 0..100)\n");
    }
}
