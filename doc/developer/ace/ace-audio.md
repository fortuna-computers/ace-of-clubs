# ace/audio.h

Sound. The kernel mixes every source into one output (the headphone jack and the speaker), so programs never fight over it; the master volume applies to all of them. The system beep, the 16-channel synthesizer and PCM streams are available. Every call returns -1 and sets `errno` on failure. In Lua (`ace` module, [`lua-ace.md`](../lua/lua-ace.md)) a failure gives `nil, message, errno`, as `io.open` does.

See also the [`beep`](../../user/apps/shell/beep.md) command.

## Functions

- [`ace_beep`](#ace_beep)
- [`ace_audio_volume`](#ace_audio_volume), [`ace_audio_set_volume`](#ace_audio_set_volume)
- [`ace_audio_speaker`](#ace_audio_speaker), [`ace_audio_set_speaker`](#ace_audio_set_speaker)
- [`ace_synth_play`](#ace_synth_play), [`ace_synth_set`](#ace_synth_set), [`ace_synth_release`](#ace_synth_release)
- [`ace_pcm_open`](#ace_pcm_open)

## ace_beep

### Synopsis

```c fragment
int ace_beep(void);
```

### Description

Plays the system beep and returns at once: an 880 Hz tone of 100 ms with short fades, so it does not click. A beep requested while one plays starts it over; beeps do not queue. The master volume applies.

### Return value

0, or -1 with `ENODEV` (there is no audio: the mixer did not start at boot).

### Notes

Lua: `ace.beep()` returns `true`.

## ace_audio_volume

### Synopsis

```c fragment
int ace_audio_volume(void);
```

### Description

Returns the master volume, 0 (quiet) to 100 (full).

### Return value

The volume, or -1 with `ENODEV` (there is no audio).

## ace_audio_set_volume

### Synopsis

```c fragment
int ace_audio_set_volume(int v);
```

### Description

Sets the master volume, 0 to 100. It applies at once to every sound and is saved on the SD card (`/sd/var/volume`) about a second after the last change, so a slider can call it on every step. A reboot within that second loses the change. Nothing tells other programs about the change: they see it when they read it again.

### Return value

0, or -1 with `EINVAL` (out of range) or `ENODEV` (there is no audio).

## ace_audio_speaker

### Synopsis

```c fragment
#include <ace/audio.h>

int ace_audio_speaker(void);
```

### Description

Returns 1 when the speaker plays and 0 when it is off. The headphones play only when it is 0.

### Return value

1 or 0, or -1 with `ENODEV` (there is no audio).

## ace_audio_set_speaker

### Synopsis

```c fragment
#include <ace/audio.h>

int ace_audio_set_speaker(int on);
```

### Description

Switches the speaker: `on` is 1 (plays) or 0 (off). It applies at once and is saved on the SD card (`/sd/var/speaker`) about a second after the last change; a reboot within that second loses the change. The headphones play only with the speaker off.

### Return value

0, or -1 with `EINVAL` (`on` is not 0 or 1) or `ENODEV` (there is no audio).

### Notes

Lua: `ace.audio_volume()`, `ace.audio_set_volume(v)`, `ace.audio_speaker()` (a boolean), `ace.audio_set_speaker(on)` (a boolean).

## Synthesizer

The kernel mixes 16 channels. A note has a waveform (`ACE_SYNTH_SQUARE`, `ACE_SYNTH_SINE`, `ACE_SYNTH_TRIANGLE`, `ACE_SYNTH_NOISE`), a frequency (`ACE_SYNTH_HZ_MIN` 20 to `ACE_SYNTH_HZ_MAX` 20000 Hz), a level (0-100, 100 is full scale) and an ADSR envelope:

```c fragment
typedef struct {
    uint16_t attack_ms, decay_ms, release_ms;   // 0..ACE_SYNTH_TIME_MAX (10000); 0 jumps
    uint8_t  sustain;                           // 0..100, % of the note's level
} ace_adsr_t;
```

The level rises to the note's level in `attack_ms`, falls to `sustain` in `decay_ms` and holds until `ace_synth_release`, then falls to 0 in `release_ms`. With `sustain` 0 the note ends by itself after the decay. Passing `NULL` as the envelope means attack 5 ms, decay 0, sustain 100 %, release 50 ms.

A note is named by a handle (>= 16) that stays valid until the note ends. Handles are tied to the process: another process's handle fails with `EPERM`, and an ended or stolen note's handle fails with `ESTALE` (a handle is never reused for another note). A process's notes are released when it ends.

When every channel is taken, a `ACE_SYNTH_LOW` note fails with `EBUSY`; an `ACE_SYNTH_HIGH` note steals the channel of a releasing note, else the oldest LOW note, else the oldest HIGH note (the stolen note fades out in about 1 ms, so there is no click). The master volume applies.

## ace_synth_play

```c fragment
int ace_synth_play(int prio, int wave, const ace_adsr_t *env, uint32_t hz, int level);
```

Starts a note and returns its handle. Lua: `ace.synth_play(wave, hz, level [, env [, prio]])`, names instead of enums (see [`lua-ace.md`](../lua/lua-ace.md#audio)). Errors: `EINVAL` (a bad priority, waveform, frequency, level, time or sustain), `EBUSY` (LOW priority, no free channel), `ENODEV` (no audio).

## ace_synth_set

```c fragment
int ace_synth_set(int handle, uint32_t hz, int level);
```

Changes a note's frequency (at once, the phase goes on, no click) and level (ramped over the next block, so slides have no zipper noise). Allowed while the note releases. Returns 0. Lua: `ace.synth_set(handle, hz, level)`. Errors: `EINVAL` (a handle below 16, or a bad frequency or level), `EPERM`, `ESTALE`.

## ace_synth_release

```c fragment
int ace_synth_release(int handle);
```

Starts the note's release. Returns 0. Lua: `ace.synth_release(handle)`. Errors as `ace_synth_set`; `ESTALE` also for a note that is already releasing.

## ace_pcm_open

```c fragment
int ace_pcm_open(uint32_t rate, int bits, int channels);
```

Opens a stream for raw samples and returns its file descriptor (write-only). `rate` is 8000 to 48000 Hz, `bits` 8 (unsigned) or 16 (signed, little endian), `channels` 1 (heard on both sides) or 2 (interleaved left, right). The kernel converts to the mixer's 44.1 kHz stereo; at most 2 streams play at once. Samples are full scale before the master volume, so keep them well below the 16-bit limit (the beep peaks at 8000).

- `write` takes any length and blocks while the stream's buffer (about 186 ms) is full, so a loop writing a file plays it in real time. A byte count that is not a whole sample frame is kept until the rest arrives. Ctrl-C interrupts a blocked write.
- With `O_NONBLOCK` (`fcntl`), `write` takes what fits, or fails with `EAGAIN` when nothing does. `poll` reports `POLLOUT` when a quarter of the buffer is free.
- `close` returns at once; what is queued plays out and then the stream's slot frees (a new open may get `EBUSY` for up to about 190 ms). Streams are closed when the program ends.
- If the program writes too slowly the stream plays silence (an underrun, counted by `audio` in kshell).
- `read` fails with `EBADF`, `lseek` with `ESPIPE`.

Returns the fd. Lua: `ace.pcm_open(rate, bits, channels)` gives the fd as an integer for `posix.write` and `posix.close`. Errors: `EINVAL` (bad rate, bits or channels), `EBUSY` (both streams are taken), `ENODEV` (no audio), `EMFILE` (no free fd).

## Example

A "pew": a falling square wave.

```c
#include <ace/audio.h>
#include <unistd.h>

int main(void)
{
    const ace_adsr_t env = { 2, 0, 80, 100 };
    int h = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &env, 1200, 30);
    if (h < 0)
        return 1;
    for (int hz = 1200; hz > 300; hz -= 30) {
        ace_synth_set(h, (uint32_t)hz, 30);
        usleep(10000);   // one tick: the shortest sleep
    }
    ace_synth_release(h);
    usleep(100000);   // let the release be heard before the program ends
    return 0;
}
```

A PCM stream: half a second of 440 Hz, 8-bit mono at 8000 Hz.

```c
#include <ace/audio.h>
#include <stdint.h>
#include <unistd.h>

int main(void)
{
    uint8_t buf[4000];   // 0.5 s
    for (int i = 0; i < 4000; i++)
        buf[i] = (i % 18) < 9 ? 160 : 96;   // 128 is silence
    int fd = ace_pcm_open(8000, 8, 1);
    if (fd < 0)
        return 1;
    write(fd, buf, sizeof buf);
    close(fd);   // the rest plays out
    return 0;
}
```
