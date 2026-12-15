# Sound

The game library plays sound through the system's synthesizer: a beep and
synthesized effects (sfx), declared in [game.h](game-h.md). Music, samples
and Lua come in later releases of the library. Compile with `$(ACE_GAME)`
as usual; nothing else is needed.

## Functions

- `game_beep`
- `game_sfx_play`, `game_sfx_set`, `game_sfx_stop`
- `game_audio_pause`

## Synopsis

```c fragment
int game_beep(void);

typedef struct {
    uint8_t  wave;        // ACE_SYNTH_SQUARE, SINE, TRIANGLE or NOISE
    uint8_t  level;       // 0-100
    uint16_t hz, hz_end;  // pitch, and where a slide ends (0: no slide)
    uint16_t ms;          // length before release (0: held)
    ace_adsr_t env;       // envelope; all zero: the synthesizer's default
} game_sfx;

int game_sfx_play(const game_sfx *s);
void game_sfx_set(int h, uint32_t hz, int level);
void game_sfx_stop(int h);
void game_audio_pause(bool on);
```

## Description

`game_beep` plays the system beep (`ace_beep`).

`game_sfx_play` starts a note of the synthesizer and returns a handle. `hz`
is 20-20000. With `ms` set, the note is released after `ms` milliseconds
(the release time of `env` follows). With `hz_end` also set, the pitch
slides from `hz` to `hz_end` over `ms`, evenly in musical pitch (an
exponential slide: an octave takes the same time wherever it starts). With
`ms` 0 the note is **held** until `game_sfx_stop`, and `hz_end` is ignored.
`env` is the attack, decay, sustain and release of `<ace/audio.h>`
(`ace_adsr_t`); leave it all zero for the default (attack 5 ms, release 50
ms).

`game_sfx_set` changes a playing effect's pitch and level at once and
cancels its slide: a held engine sound follows the throttle this way.
`game_sfx_stop` releases the effect. Both ignore a handle that is stale (the
effect ended, or the kernel's synthesizer gave its channel to a newer
note), and `game_sfx_set` ignores a pitch or level out of range (logged).

All effects have the synthesizer's high priority. The library keeps 16
effects at once. `game_audio_pause(true)` releases every effect (a game
calls it when it pauses); `game_audio_pause(false)` does nothing yet, and
later also resumes music.

## The audio thread

`game_open` starts a thread in the game's process that steps the slides
and ends the timed effects every 5 ms, and `game_close` stops it and
releases every effect. So sound keeps its time when the game's loop
stalls, and the sound calls are safe to make from the game's callbacks.

## Return value

`game_beep`: 0, or -1 and `errno` (`ENODEV`: no audio). `game_sfx_play`:
the handle (0 or more), or -1 and `errno`: `EINVAL` (a field out of range;
the library logs `game: sfx: <what>`), `EBUSY` (all 16 effects in use),
`ENODEV` (no audio). All sound calls return -1 and `EBADF` before
`game_open`.

## Example

A short rising blip, and an engine sound that follows a variable:

```c fragment
game_sfx blip = { .wave = ACE_SYNTH_SQUARE, .level = 60,
                  .hz = 660, .hz_end = 1320, .ms = 60 };
game_sfx_play(&blip);

game_sfx engine = { .wave = ACE_SYNTH_NOISE, .level = 40, .hz = 200 };
int h = game_sfx_play(&engine);
game_sfx_set(h, 400, 70);       // more throttle
game_sfx_stop(h);
```
