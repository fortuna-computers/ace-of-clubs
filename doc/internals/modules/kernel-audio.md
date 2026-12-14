# audio.h

Audio mixer (task 11.2c, DECISIONS "Mixer (11.2c)" in
.claude/modules/kernel/audio.md).

A kernel task adds up the sound sources, applies the master volume, keeps
the sum from clipping and writes it to the I2S output ([i2s_out.h](../drivers/drv-i2s_out.md)).
When no source is active it writes nothing and sleeps: the driver plays
silence on its own. Sources plug in by registration: each one is a fill
function the mixer calls once per block of `AUDIO_BLOCK` frames.

Output is 44.1 kHz, 16-bit, interleaved L,R. The master volume is saved in
`AUDIO_VOLUME_FILE` on the SD card. The mixer task is `audio_mix` (priority 10, core 1).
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
- [`audio_stats`](#audio_stats)

## Types and constants

```c fragment
#define AUDIO_RATE           44100
#define AUDIO_BLOCK          256     // frames per mixed block (5.8 ms)
#define AUDIO_MAX_SOURCES    8
#define AUDIO_VOLUME_MAX     100
#define AUDIO_VOLUME_DEFAULT 50
#define AUDIO_VOLUME_FILE    "/sd/var/volume"   // one line, e.g. "50\n"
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
    uint32_t beeps;      // audio_beep calls that played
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

Set the master volume, 0..AUDIO_VOLUME_MAX; it applies at once (ramped over
a block, no click) and is saved when it changed. The gain is (v/100) squared.
`ESP_ERR_INVALID_ARG` out of range. When saving fails (no SD card) the volume
still applies and the error is returned, so a caller can say "not saved".

## audio_get_volume

### Synopsis

```c fragment
int audio_get_volume(void);
```

### Description

The master volume now.

## audio_stats

### Synopsis

```c fragment
void audio_stats(audio_stats_t *out);
```

### Description

Copy the counters out. All zero before audio_init(). out NULL does nothing.
