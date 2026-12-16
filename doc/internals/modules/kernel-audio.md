# audio.h

Audio mixer (task 11.2c, DECISIONS "Mixer (11.2c)" in
.claude/modules/kernel/audio.md).

A kernel task adds up the sound sources, applies the master volume, keeps
the sum from clipping and writes it to the I2S output ([i2s_out.h](../drivers/drv-i2s_out.md)).
When no source is active it writes nothing and sleeps: the driver plays
silence on its own. Sources plug in by registration: each one is a fill
function the mixer calls once per block of `AUDIO_BLOCK` frames.

Output is 44.1 kHz, 16-bit, interleaved L,R. The master volume is saved in
`AUDIO_VOLUME_FILE` on the SD card, and the speaker switch in `AUDIO_SPEAKER_FILE` (`on` or `off`; missing or bad means on). The mixer task is `audio_mix` (priority 10, core 1).
After the volume the mixer applies a peak limiter (instant attack, about 200 ms
release) and a hard clamp to +-32767, so the sum never clips.

Kernel-internal interface (not available to programs). Functions return `esp_err_t` (`ESP_OK` or an error).

## Functions

- [`audio_add_source`](#audio_add_source)
- [`audio_init`](#audio_init)
- [`audio_wake`](#audio_wake)
- [`audio_beep`](#audio_beep)
- [`audio_set_volume`](#audio_set_volume)
- [`audio_get_volume`](#audio_get_volume)
- [`audio_set_speaker`](#audio_set_speaker), [`audio_get_speaker`](#audio_get_speaker)
- [`audio_stats`](#audio_stats)
- [`synth_play`](#synth_play)
- [`synth_set`](#synth_set)
- [`synth_release`](#synth_release)
- [`synth_release_owner`](#synth_release_owner)
- [`synth_busy`](#synth_busy)
- [`audio_pcm_open`](#audio_pcm_open)
- [`audio_pcm_write`](#audio_pcm_write)
- [`audio_pcm_space`](#audio_pcm_space)
- [`audio_pcm_set_space_hook`](#audio_pcm_set_space_hook)
- [`audio_pcm_close`](#audio_pcm_close)

## Types and constants

The synthesizer's envelope (`audio/synth_adsr.h`): times in milliseconds (0 to
10000, 0 jumps), sustain 0..100 % of the note's level. Same layout as the
program-side `ace_adsr_t`.

```c fragment
typedef struct {
    uint16_t attack_ms, decay_ms, release_ms;
    uint8_t  sustain;
} synth_adsr_t;
```

`SYNTH_PRIO_LOW` (0) and `SYNTH_PRIO_HIGH` (1) are the priorities.

```c fragment
#define AUDIO_RATE           44100
#define AUDIO_BLOCK          256     // frames per mixed block (5.8 ms)
#define AUDIO_MAX_SOURCES    8
#define AUDIO_VOLUME_MAX     100
#define AUDIO_VOLUME_DEFAULT 50
#define AUDIO_VOLUME_FILE    "/sd/var/volume"   // one line, e.g. "50\n"
#define AUDIO_SPEAKER_FILE   "/sd/var/speaker"  // one line, "on" or "off"
```

A sound source. Adds nframes of interleaved L,R samples (16-bit range, the
accumulator is 32-bit) into acc, which holds the sources before it. Runs in
the mixer task and must not block. Returns false when it has no sound now.

```c fragment
typedef bool (*audio_fill_fn)(int32_t *acc, size_t nframes);
```

Counters, as audio_stats() reports them.

```c fragment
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
```

## audio_add_source

### Synopsis

```c fragment
esp_err_t audio_add_source(const char *name, audio_fill_fn fill);
```

### Description

Register a source, before audio_init(). The name is for the log. Sources
are never removed. `ESP_ERR_INVALID_ARG` for a NULL name or fill,
`ESP_ERR_INVALID_STATE` after audio_init(), `ESP_ERR_NO_MEM` for a ninth
(the built-in test source takes one of the eight).

## audio_init

### Synopsis

```c fragment
esp_err_t audio_init(void);
```

### Description

Read the saved volume and start the mixer task. Call once at boot, after
i2s_out_init() and after the SD card is mounted (the volume is read from
it; a missing or bad file means AUDIO_VOLUME_DEFAULT). `ESP_ERR_INVALID_STATE`
when the I2S output is not up or this is called twice.

## audio_wake

### Synopsis

```c fragment
void audio_wake(void);
```

### Description

A source has sound to play: wake the mixer if it is idle. Safe from a task
or an interrupt handler. Does nothing before audio_init().

## audio_beep

### Synopsis

```c fragment
esp_err_t audio_beep(void);
```

### Description

Play the system beep through the mixer: 880 Hz sine, 100 ms, 5 ms linear
fades, peak 8000 before the master volume, the same on both sides. A beep
requested while one plays starts it over (the fade-in again); nothing queues.
Safe from an interrupt handler. `ESP_ERR_INVALID_STATE`: `audio_init()` did
not succeed.

The beep is a mixer source (`kernel/audio/beep.c`, generator in `beep_gen.c`).
The same call runs on each rising edge of the card's BEEP line (GPIO 38, input
with pull-down): each edge is one fixed 100 ms beep, the falling edge is
ignored. Programs use [`ace_beep`](../../developer/ace/ace-audio.md).

## audio_set_volume

### Synopsis

```c fragment
esp_err_t audio_set_volume(int v);
```

### Description

Sets the master volume (0..`AUDIO_VOLUME_MAX`); applies from the next block
(ramped, no click) and is saved to `AUDIO_VOLUME_FILE` about 1 s after the last
change, by the `audio_save` task (priority 2): each change wakes it, it waits
for 1 s without changes, then writes the volume and the speaker file, each if
its value differs from the last one saved. A failed write is logged and counted in `save_errors`; the volume still
applies. The gain is (v/100) squared. `ESP_ERR_INVALID_ARG`: out of range.
`ESP_ERR_INVALID_STATE`: `audio_init` did not succeed.

## audio_set_speaker

### Synopsis

```c fragment
esp_err_t audio_set_speaker(bool on);
```

### Description

Switches between the speaker (on) and the headphones (off): the amp and the I2S slot width. The headphones play only with the speaker off, and click when it toggles. Saved to
`AUDIO_SPEAKER_FILE` about 1 s after the last change, by the same `audio_save`
task as the volume. `ESP_ERR_INVALID_STATE`: `audio_init` did not succeed.

## audio_get_speaker

### Synopsis

```c fragment
int audio_get_speaker(void);
```

### Description

1 on, 0 off, -1 when `audio_init` did not succeed.

## audio_get_volume

### Synopsis

```c fragment
int audio_get_volume(void);
```

### Description

The master volume, or -1 when `audio_init` did not succeed.

## audio_stats

### Synopsis

```c fragment
void audio_stats(audio_stats_t *out);
```

### Description

Copy the counters out. All zero before audio_init(). out NULL does nothing.

## synth_play

### Synopsis

```c fragment
int synth_play(int owner, int prio, int wave, const synth_adsr_t *env, uint32_t hz, int level);
```

### Description

Start a note and return its handle (>= 16), or a negative errno (like
`proc_kill`). `owner` is a pid (kshell and the kernel use 0). `wave` is 0..3
(square, sine, triangle, noise), `env` NULL means attack 5 ms, decay 0,
sustain 100 %, release 50 ms; `hz` 20..20000 (for noise, the rate the random
value changes); `level` 0..100, where 100 is amplitude 8000 before the master
volume.

A free channel is taken. Otherwise a HIGH note steals a releasing LOW note,
then the oldest LOW, then the oldest HIGH; a stolen note is cut with a ~1 ms
fade. Errors: `-EINVAL` for a bad argument, `-EBUSY` for a LOW note with no
free channel, `-ENODEV` when the mixer is not running. A sustain of 0 makes a
note that decays to silence and frees itself.

The handle is `generation << 4 | channel`; the generation changes each time a
channel is taken, so the handle of an ended or stolen note is recognized.
The synthesizer is a mixer source (`kernel/audio/synth.c`, core in
`synth_core.c`).

## synth_set

### Synopsis

```c fragment
int synth_set(int owner, int handle, uint32_t hz, int level);
```

### Description

Change a note's pitch (at once, the phase keeps going: no click) and level
(ramped over one block). It works during the release. `-EINVAL` for a
malformed handle (< 16) or `hz`/`level` out of range, `-EPERM` for another
owner's note, `-ESTALE` when the note ended or was stolen.

## synth_release

### Synopsis

```c fragment
int synth_release(int owner, int handle);
```

### Description

Start a note's release. The same errors as `synth_set`; a note that is already
releasing gives `-ESTALE`.

## synth_release_owner

### Synopsis

```c fragment
void synth_release_owner(int owner);
```

### Description

Release every note of an owner (a process, at exit): the notes get their
release time, not a cut.

## synth_busy

### Synopsis

```c fragment
int synth_busy(void);
```

### Description

Channels in use, 0..16 (kshell `audio` shows it).

## audio_pcm_open

### Synopsis

```c fragment
#define AUDIO_PCM_STREAMS 2
#define AUDIO_PCM_FRAMES  8192      // ring per stream, output frames (~186 ms)
typedef struct audio_pcm audio_pcm_t;

esp_err_t audio_pcm_open(uint32_t rate, int bits, int channels, audio_pcm_t **out);
```

### Description

Open a PCM stream: raw samples of `rate` Hz (8000..48000), `bits` 8 (unsigned)
or 16 (signed, little-endian), `channels` 1 or 2, converted to 44.1 kHz stereo
16-bit by linear interpolation and mixed at full scale (before the master
volume). At most `AUDIO_PCM_STREAMS` at once. `ESP_ERR_INVALID_ARG` for a bad
format, `ESP_ERR_NOT_FOUND` when both streams are busy (a closed stream still
playing out counts), `ESP_ERR_INVALID_STATE` when the mixer is not running.
The source is `kernel/audio/pcm.c`; the converter (`pcm_conv.c`) and the ring
(`pcm_ring.c`) are pure C, tested on the host.

## audio_pcm_write

### Synopsis

```c fragment
size_t audio_pcm_write(audio_pcm_t *s, const void *buf, size_t len);
```

### Description

Convert and queue as many whole input frames of `buf` as fit in the ring; a
trailing partial frame (up to 3 bytes) is kept for the next write. Never
blocks. Returns the bytes taken: 0 when the ring is full or the stream is
closed. Wakes the mixer when it queued frames. Two threads may write one
stream (a mutex orders them).

## audio_pcm_space

### Synopsis

```c fragment
size_t audio_pcm_space(const audio_pcm_t *s);
```

### Description

Free output frames in the ring (`AUDIO_PCM_FRAMES` when empty).

## audio_pcm_set_space_hook

### Synopsis

```c fragment
void audio_pcm_set_space_hook(audio_pcm_t *s, void (*hook)(void *arg), void *arg);
```

### Description

Register a function the mixer calls when the free space reaches
`AUDIO_PCM_FRAMES / 4` from below, and when a closed stream finishes playing
out. It runs in the mixer task and must not block. `NULL` removes it.

## audio_pcm_close

### Synopsis

```c fragment
void audio_pcm_close(audio_pcm_t *s);
```

### Description

Stop taking writes. What is queued plays out, then the slot frees itself.
Returns at once; `s` is invalid afterwards.
