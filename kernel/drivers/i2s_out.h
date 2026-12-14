// I2S audio output: the PCM5102 DAC (headphones) and the NS4168 amplifier
// (speaker), which share one I2S output.
//
// Fixed 44.1 kHz, 16-bit data. The clocks run from i2s_out_init() on and the
// DMA sends silence when nobody writes, so the DAC never sees the clocks stop
// (that is what pops). Mechanism only: mixing and volume belong to the audio
// module above this one.
//
// The output is mono. The callers write stereo frames, and the driver sends
// (L+R)/2 in both slots, because the left slot of the audio kit is dead on
// the hardware. If it gets fixed, real stereo is a change inside the driver.
// Pins: BCK GPIO 40, LRCK GPIO 41, DIN GPIO 42, speaker CTRL GPIO 2.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// The output rate, in frames a second.
#define I2S_OUT_RATE 44100

// Counters, as i2s_out_stats() reports them.
typedef struct {
    uint64_t frames;     // frames written since boot
    uint32_t timeouts;   // writes that gave up after 1 s
    uint32_t slot_bits;  // the I2S slot width on the wire
    uint32_t rate;       // frames a second
} i2s_out_stats_t;

// Start the I2S output and the clocks, and turn the speaker on. Call once
// at boot. ESP_OK, or the failing ESP-IDF call's error (logged by name);
// after a failure every other call gives ESP_ERR_INVALID_STATE.
esp_err_t i2s_out_init(void);

// Queue nframes of interleaved 16-bit L,R samples. Blocks until the DMA ring
// has room, so a caller that writes in a loop is paced at the output rate.
// nframes 0 is ESP_OK. ESP_ERR_INVALID_STATE before i2s_out_init();
// ESP_ERR_INVALID_ARG for frames NULL with nframes above 0; ESP_ERR_TIMEOUT
// if the ring has not drained in 1 s (counted in the stats). One writer is
// the design; two writers' blocks stay whole.
esp_err_t i2s_out_write(const int16_t *frames, size_t nframes);

// Turn the speaker amplifier on or off (its CTRL pin). The headphone jack
// is not affected: it has no switch.
void i2s_out_speaker(bool on);

// Whether the speaker amplifier is on. False before i2s_out_init().
bool i2s_out_speaker_on(void);

// Copy the counters out. All zero before i2s_out_init(). out NULL does nothing.
void i2s_out_stats(i2s_out_stats_t *out);
