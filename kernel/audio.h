// Audio mixer (task 11.2c, DECISIONS "Mixer (11.2c)" in
// .claude/modules/kernel/audio.md).
//
// A kernel task adds up the sound sources, applies the master volume, keeps
// the sum from clipping and writes it to the I2S output (drivers/i2s_out.h).
// When no source is active it writes nothing and sleeps: the driver plays
// silence on its own. Sources plug in by registration: each one is a fill
// function the mixer calls once per block of AUDIO_BLOCK frames.
//
// Output is 44.1 kHz, 16-bit, interleaved L,R. The master volume is saved in
// AUDIO_VOLUME_FILE on the SD card.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define AUDIO_RATE           44100
#define AUDIO_BLOCK          256     // frames per mixed block (5.8 ms)
#define AUDIO_MAX_SOURCES    8
#define AUDIO_VOLUME_MAX     100
#define AUDIO_VOLUME_DEFAULT 50
#define AUDIO_VOLUME_FILE    "/sd/var/volume"   // one line, e.g. "50\n"

// A sound source. Adds nframes of interleaved L,R samples (16-bit range, the
// accumulator is 32-bit) into acc, which holds the sources before it. Runs in
// the mixer task and must not block. Returns false when it has no sound now.
typedef bool (*audio_fill_fn)(int32_t *acc, size_t nframes);

// Register a source, before audio_init(). The name is for the log. Sources
// are never removed. ESP_ERR_INVALID_ARG for a NULL name or fill,
// ESP_ERR_INVALID_STATE after audio_init(), ESP_ERR_NO_MEM for a ninth.
esp_err_t audio_add_source(const char *name, audio_fill_fn fill);

// Read the saved volume and start the mixer task. Call once at boot, after
// i2s_out_init() and after the SD card is mounted (the volume is read from
// it; a missing or bad file means AUDIO_VOLUME_DEFAULT). ESP_ERR_INVALID_STATE
// when the I2S output is not up or this is called twice.
esp_err_t audio_init(void);

// A source has sound to play: wake the mixer if it is idle. Safe from a task
// or an interrupt handler. Does nothing before audio_init().
void audio_wake(void);

// Play the system beep (880 Hz, 100 ms) through the mixer; a beep while one
// plays starts it over. Safe from an interrupt handler. ESP_ERR_INVALID_STATE:
// audio_init() did not succeed.
esp_err_t audio_beep(void);

// Set the master volume, 0..AUDIO_VOLUME_MAX; it applies at once (ramped over
// a block, no click) and is saved when it changed. ESP_ERR_INVALID_ARG out of
// range. When saving fails (no SD card) the volume still applies and the
// error is returned, so a caller can say "not saved".
esp_err_t audio_set_volume(int v);

// The master volume now.
int audio_get_volume(void);

// Counters, as audio_stats() reports them.
typedef struct {
    bool     running;    // false = idle, waiting for audio_wake()
    uint64_t blocks;     // blocks mixed and written since boot
    uint64_t limited;    // blocks where the limiter lowered the gain
    uint32_t timeouts;   // writes to the I2S driver that timed out
    int      volume;
    uint32_t beeps;      // audio_beep calls that played
} audio_stats_t;

// Copy the counters out. All zero before audio_init(). out NULL does nothing.
void audio_stats(audio_stats_t *out);
