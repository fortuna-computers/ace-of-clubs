# Sound

The game library plays sound through the system's synthesizer: a beep and
synthesized effects (sfx) and music written in MML, declared in
[game.h](game-h.md). Samples (WAV, MP3, XM, MOD files) are played through the kernel's PCM
stream, and music can be a file streamed from disk. In Lua the same calls are `game.audio` ([Games in Lua](game-lua.md#gameaudio)). Compile with the game
library as usual; nothing else is needed.

## Functions

- `game_beep`
- `game_sfx_play`, `game_sfx_set`, `game_sfx_stop`
- `game_sound_load`, `game_sound_load_mem`, `game_sound_play`, `game_sound_free`
- `game_music_mml`, `game_music_file`, `game_music_stop`, `game_music_level`, `game_music_playing`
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

int  game_music_mml(const char *mml, bool loop);
void game_music_stop(void);
void game_music_level(int level);
bool game_music_playing(void);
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
effects at once. `game_audio_pause(true)` releases every effect and the
music's sounding notes and freezes the music's clock (a game calls it when it
pauses); `game_audio_pause(false)` lets the music go on from where it was
(notes start again at the next event, not in the middle of a note).

## Music: MML

`game_music_mml(text, loop)` plays a tune of up to 4 voices on the
synthesizer (one note at a time per voice), replacing any music playing.
`loop` true repeats it until `game_music_stop`; false plays it once, after
which `game_music_playing` is false. `game_music_level(0-100)` scales the
volume of the tune's notes from the next note on (default 100; out of range
is clamped). One music at a time.

The text is MML. Voices are separated by `;`; each has its own octave,
length, volume, wave and envelope. Spaces, newlines and `|` (bar lines) are
ignored; letters may be upper or lower case, except `E`.

| Command | Meaning |
|---|---|
| `a`-`g` | A note, then an optional `+` or `#` (sharp) or `-` (flat), then an optional length: `c4`, `f+8.`, `b-2`. Pitch is equal temperament, A in octave 4 is 440 Hz. |
| `r` | A rest, with an optional length. |
| length | 1, 2, 4, 8, 16, 32 or 64 (a whole note divided by it), followed by up to 4 dots (each adds half of the previous). Without one, the `l` length. |
| `l`*n* | The default length (and dots: `l8.`), at first 4. |
| `o`*n*, `>`, `<` | Octave 0-8 (at first 4); `>` one up, `<` one down. Pitches below 20 Hz or above 20 kHz are clamped. |
| `t`*n* | Tempo, 32-255 quarter notes per minute (default 120). One tempo for the whole tune: only before the first note or rest of voice 1. |
| `v`*n* | Volume of the following notes, 0-100 (at first 80). |
| `w`*n* | Wave: 0 square (at first), 1 sine, 2 triangle, 3 noise. In a noise voice the note's pitch sets the noise rate, which makes drums. |
| `E`*a*`,`*d*`,`*s*`,`*r* | Envelope of the following notes: attack, decay and release in ms (0-65535), sustain 0-100 %. At first the synthesizer's default. |
| `[` ... `]`*n* | Repeat the part *n* times, 2-99. Up to 4 levels deep. |
| `&` | A tie: `c4&c8` is one note of 4 + 8. Both notes must have the same pitch. |

A note sounds for 7/8 of its length, so two equal notes in a row are heard
apart (a tie keeps one note sounding). Tunes have up to 4096 events per
voice (a note is two events) after the repeats are expanded.

```c fragment
// Two voices: a melody on a square wave and a triangle bass.
game_music_mml("t140 v70 o5 [e8 g8 a4 g4]2 e8 d8 c2 r2;"
               "w2 v90 o3 [c4 g4 c4 g4]4", true);
```

Errors: `game_music_mml` returns -1 with `errno` `EINVAL` for bad text and logs
`game: mml: voice V col C: <what>` (the column counts in the voice's own
text), for example `game: mml: voice 2 col 14: bad length 3`. `ENOMEM` when
memory runs out. A tune that is all rests, or has more than 4 voices, is an
error too. The old music, if any, goes on after an error.

Music notes have the synthesizer's low priority: an effect takes a channel
from a note, never the other way. When the synthesizer has no free channel
for a note, that note is skipped (the library logs it once per tune).

## Samples

`game_sound_load(path)` (or `game_sound_load_mem(buf, n)`, which does not keep
`buf`) decodes a whole WAV, MP3, XM or MOD file into memory (PSRAM) as 16-bit
samples at the file's own rate, mono or stereo, and returns a handle.
`game_sound_play(snd, level)` starts it at level 0-100; the audio thread mixes up to 8 playing
sounds into one 44.1 kHz stereo stream (linear resampling, sum and clamp), and
starting a ninth takes the oldest one's place. `game_sound_free` stops the
sound's voices and releases its memory; an unknown handle is ignored. Up to 32
sounds are loaded at once. A decoded sound takes 2 bytes per sample, so a
10 s stereo 44.1 kHz effect takes 1.7 MB: keep samples short. An MP3 decodes on the
caller's stack, so the program needs a 32 KB one. `game_audio_pause(true)`
freezes the playing sounds.

The stream is opened at the first load and closed by `game_close`. The
system has one at a time: with another program playing, a load fails with
`EBUSY`. Loading fails with `ENOENT` (no file), `EINVAL` (not WAV, MP3, XM or MOD,
or empty), `ENOMEM`, `ENOSPC` (32 loaded). `game_sound_play` fails with
`EBADF` (unknown handle) or `EINVAL` (level out of range).

A MOD is a sample too, but a process opens one MOD at a time: loading a MOD
while a MOD plays as music fails with `EBUSY`.

## Music files

`game_music_file(path, loop)` plays a WAV, MP3, XM or MOD file as the music.
Unlike a sample it is not loaded: the audio thread decodes it a block at a
time (256 frames) and mixes it into the stream with the samples, so a long
track costs a few KB of memory. It replaces any music, a tune or another
file, and `game_music_stop`, `game_music_level`, `game_music_playing` and
`game_audio_pause` work the same on both. With `loop` the track restarts
at its end without a gap; without, `game_music_playing` turns false at the
end. The file is opened in the call, so a missing or unsupported file fails
at once: `ENOENT`, `EINVAL` (not WAV, MP3, XM or MOD, or a rate above 175 kHz),
`EBUSY` (another program holds the PCM stream), `ENODEV`. A read error later
is logged (`game: music: <path>: <reason>`) and the music stops.

Decoding runs on the audio thread with the game's lock released, so game
calls never wait on it. An MP3 costs about 3 ms of CPU per 26 ms frame, so
a track plus effects leaves room for the game, but a MOD or MP3 can still be
heavy next to a busy drawing loop, and an XM costs about 0.8 microseconds a frame for each
channel it plays (29 % of real time with 8 channels all sounding): measure on the board. The thread has a 32
KB stack for the MP3 decoder. Starting a MOD while one plays (a track change)
closes the old one first.

## The audio thread

`game_open` starts a thread in the game's process that steps the slides,
ends the timed effects and plays the music's notes every 5 ms, and `game_close` stops it and
releases every effect and the music. So sound keeps its time when the game's loop
stalls, and the sound calls are safe to make from the game's callbacks.

## Return value

`game_beep`: 0, or -1 and `errno` (`ENODEV`: no audio). `game_sfx_play`:
the handle (0 or more), or -1 and `errno`: `EINVAL` (a field out of range;
the library logs `game: sfx: <what>`), `EBUSY` (all 16 effects in use),
`ENODEV` (no audio). All sound calls return -1 and `EBADF` before
`game_open` (`game_music_playing` says false).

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
