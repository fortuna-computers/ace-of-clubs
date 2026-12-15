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
#include "audio/synth_adsr.h"

#define AUDIO_RATE           44100
#define AUDIO_BLOCK          256     // frames per mixed block (5.8 ms)
#define AUDIO_MAX_SOURCES    8
#define AUDIO_VOLUME_MAX     100
#define AUDIO_VOLUME_DEFAULT 50
#define AUDIO_VOLUME_FILE    "/sd/var/volume"   // one line, e.g. "50\n"
#define AUDIO_SPEAKER_FILE   "/sd/var/speaker"  // one line, "on" or "off"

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

// Sets the master volume (0..AUDIO_VOLUME_MAX); applies from the next block
// (ramped, no click) and is saved to AUDIO_VOLUME_FILE about 1 s after the last
// change. ESP_ERR_INVALID_ARG: out of range. ESP_ERR_INVALID_STATE:
// audio_init did not succeed.
esp_err_t audio_set_volume(int v);

// The master volume, or -1 when audio_init did not succeed.
int audio_get_volume(void);

// Switches the speaker (the amp); the headphones always play. Saved to
// AUDIO_SPEAKER_FILE about 1 s after the last change. ESP_ERR_INVALID_STATE:
// audio_init did not succeed.
esp_err_t audio_set_speaker(bool on);

// 1 on, 0 off, -1 when audio_init did not succeed.
int audio_get_speaker(void);

// Counters, as audio_stats() reports them.
typedef struct {
    bool     running;    // false = idle, waiting for audio_wake()
    uint64_t blocks;     // blocks mixed and written since boot
    uint64_t limited;    // blocks where the limiter lowered the gain
    uint32_t timeouts;   // writes to the I2S driver that timed out
    int      volume;
    uint32_t saves, save_errors;   // volume file writes
    uint32_t beeps;      // audio_beep calls that played
    int      pcm_open;   // PCM streams open or draining
    uint32_t pcm_underruns;   // PCM frames played as silence because a stream ran dry
} audio_stats_t;

// Copy the counters out. All zero before audio_init(). out NULL does nothing.
void audio_stats(audio_stats_t *out);

// --- Synthesizer (task 11.3b): 16 channels of square, sine, triangle or noise
// with an ADSR envelope, mixed as a source. Calls return a value >= 0 or
// -errno (like proc_kill). `owner` is a pid (kshell and the kernel use 0).

#define SYNTH_PRIO_LOW  0   // the values of ACE_SYNTH_LOW / ACE_SYNTH_HIGH
#define SYNTH_PRIO_HIGH 1

// Start a note and return its handle (>= 16). prio SYNTH_PRIO_LOW/HIGH, wave
// 0..3 (square, sine, triangle, noise), env NULL = attack 5 ms, decay 0,
// sustain 100 %, release 50 ms, hz 20..20000 (for noise, the rate the random
// value changes), level 0..100 (100 = amplitude 8000 before the master volume).
// A free channel is taken; otherwise a HIGH note steals a releasing LOW note,
// then the oldest LOW, then the oldest HIGH; a stolen note is cut with a ~1 ms
// fade. Errors: -EINVAL a bad argument, -EBUSY a LOW note and no free channel,
// -ENODEV the mixer is not running.
int synth_play(int owner, int prio, int wave, const synth_adsr_t *env, uint32_t hz, int level);

// Change a note's pitch (at once, no click) and level (ramped over a block).
// Works during the release. -EINVAL a malformed handle or hz/level out of
// range, -EPERM another owner's note, -ESTALE the note ended or was stolen.
int synth_set(int owner, int handle, uint32_t hz, int level);

// Start a note's release. Same errors as synth_set; -ESTALE also for a note
// already releasing.
int synth_release(int owner, int handle);

// Release every note of an owner (a process at exit): they get their release,
// not a cut.
void synth_release_owner(int owner);

// Channels in use (0..16), for kshell.
int synth_busy(void);

// --- PCM streams (task 11.3c): a program writes raw samples, the kernel
// converts them to 44.1 kHz stereo 16-bit and queues them for the mixer. At
// most AUDIO_PCM_STREAMS at once. The level is full scale before the master
// volume.

#define AUDIO_PCM_STREAMS 2
#define AUDIO_PCM_FRAMES  8192      // ring per stream, output frames (~186 ms)
typedef struct audio_pcm audio_pcm_t;

// A stream of rate Hz (8000..48000), bits 8 (unsigned) or 16 (signed LE),
// channels 1 or 2. ESP_ERR_INVALID_ARG, ESP_ERR_NOT_FOUND (both streams busy,
// incl. draining), ESP_ERR_INVALID_STATE (mixer not started).
esp_err_t audio_pcm_open(uint32_t rate, int bits, int channels, audio_pcm_t **out);

// Converts and queues as many whole input frames of buf as fit; keeps a
// trailing partial frame (<= 3 bytes). Never blocks. Returns bytes taken (0
// when the ring is full or the stream is closed). Wakes the mixer when it
// queued frames.
size_t audio_pcm_write(audio_pcm_t *s, const void *buf, size_t len);

// Free output frames in the ring.
size_t audio_pcm_space(const audio_pcm_t *s);

// Called by the mixer whenever space reaches AUDIO_PCM_FRAMES/4 from below (and
// when a closed stream finishes draining); task context, must not block. NULL:
// none.
void audio_pcm_set_space_hook(audio_pcm_t *s, void (*hook)(void *arg), void *arg);

// Stops taking writes; what is queued plays out, then the slot frees itself.
// Returns at once. s is invalid after.
void audio_pcm_close(audio_pcm_t *s);
