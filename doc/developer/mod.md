# MOD reader

`<mod.h>` reads a ProTracker MOD file (or one in memory), plays it with the
[micromod](https://github.com/martincameron/micromod) replayer and hands out
16-bit signed stereo frames at 44100 Hz, with the exact length and a seek. It has
the same shape as the [WAV](wav.md) and [MP3](mp3.md) readers and, like them,
only reads: opening the sound device (`ace_pcm_open`, see
[ace/audio.h](ace/ace-audio.md)), pausing and showing the position are the
caller's.

micromod (Martin Cameron, BSD-3 licence; `sdk/mod/micromod.c` and `micromod.h`,
unchanged, with `sdk/mod/LICENSE`) is integer-only.

## Using it

Add `ACE_MOD` (the library's one source; it includes micromod) to the program's
sources: `SOURCES` in CMake, a prerequisite in make, as for [zlib](zlib.md). The
header path is already in the SDK's flags. The library is a static part of your
program, not the kernel's ABI.
For `/sys` programs it is inside `libaudio.so.1` (`USES audio`, see
[audiofile.md](audiofile.md)); this single-format recipe stays static.

- **One at a time**: micromod keeps its state in global variables, so a process
  can have one MOD open. A second `mod_open` fails with `EBUSY` until
  `mod_close`.
- **Memory**: the whole file is loaded (MODs are small: tens to hundreds of KB),
  so a file larger than `MOD_MAX_BYTES` (4 MB) is refused. `mod_open_mem` does
  not copy: the buffer must stay valid until `mod_close`.
- **Speed**: integer mixing, a few times faster than real time on a 4-channel
  song (not measured on the board).

```c
#define MOD_RATE      44100
#define MOD_MAX_BYTES (4u << 20)

typedef struct mod mod_t;
typedef struct {
    uint32_t rate;          // always 44100
    int      channels;      // always 2 (what mod_read gives)
    uint32_t frames;        // song length in frames, exact
    int      mod_channels;  // the module's own channels, 1..16
    char     title[21];     // song name, trailing spaces cut
} mod_info_t;
```

## Functions

- `mod_t *mod_open(const char *path, mod_info_t *info)`: opens and loads a file.
  `info` may be NULL. Returns NULL and sets `errno` (see Errors).
- `mod_t *mod_open_mem(const void *buf, size_t len, mod_info_t *info)`: the same
  for a MOD in memory.
- `long mod_read(mod_t *m, int16_t *out, size_t nframes)`: reads up to `nframes`
  stereo frames (two `int16_t` each). Returns the frames read, 0 at the end of the
  song. It returns fewer frames than asked only at the end.
- `int mod_seek(mod_t *m, uint32_t frame)`: the next read starts at `frame`
  (clamped to `info.frames`), rounded down to a tick. Returns 0.
- `uint32_t mod_tell(const mod_t *m)`: the frame the next read gives.
- `void mod_close(mod_t *m)`: frees the reader; NULL is fine.
- `int mod_sniff(const void *header, size_t len)`: true if the first `len` bytes
  of a file (`MOD_HEADER_BYTES`, 1084, are enough) start a module the reader
  accepts: a known signature at offset 1080. Touches no state.

## What it reads

MODs with 1 to 16 channels and a signature at offset 1080: `M.K.`, `M!K!`,
`N.T.`, `FLT4`, `xCHN` and `xxCH`. Soundtracker files with 15 instruments have no
signature and are refused. The output is always 44100 Hz stereo (the mixer's
rate). micromod pans like an Amiga (channels 1 and 4 left, 2 and 3 right); the
reader mixes a quarter of each side into the other so headphones are comfortable.
Song names are shown as ASCII; other characters become spaces.

A file whose sample data is cut short (common among MODs found online) opens, and
the missing samples are silent. A file cut before the end of its patterns, or a
buffer given to `mod_open_mem` shorter than the module's full length, is `EINVAL`.

## Length and seek

`frames` is exact: the reader walks the song's ticks once at open. A tick is
`44100 * 5 / (2 * tempo)` frames (882 at the default tempo 125, about 20 ms), and a
row is `speed` ticks (default 6). The song ends where micromod finds its end (the
last order, a jump back to an order already played, or a pattern break past the
last order); it does not loop, so replay with `mod_seek(m, 0)`. A song over one
hour is refused.

`mod_seek` restarts the song and steps its ticks up to the one at or before
`frame`, without mixing, so the position is exact to a tick (20 ms) and the notes
that began earlier sound in the right phase. Seeking costs time proportional to
the position (no audio is made, so it is quick).

## Errors

`mod_open` and `mod_open_mem` return NULL with `errno`:

- `EINVAL`: not a MOD (no known signature, text, a WAV, a buffer under 1084
  bytes), cut before the end of its patterns, shorter than its full length (memory
  only), or longer than one hour.
- `EFBIG`: the module is over `MOD_MAX_BYTES`.
- `EBUSY`: another MOD is open in this process.
- `ENOMEM`, and `open`'s and `read`'s own errors (`ENOENT`...).

## Example

Plays a file by writing its frames to a PCM stream. It needs `ACE_MOD` in the
build, so `make examples-test` does not compile it.

```c fragment
#include <stdio.h>
#include <unistd.h>
#include <ace/audio.h>
#include <mod.h>

int main(int argc, char **argv)
{
    mod_info_t info;
    mod_t *m = argc > 1 ? mod_open(argv[1], &info) : NULL;
    if (!m) { perror("mod_open"); return 1; }
    int pcm = ace_pcm_open(info.rate, 16, info.channels);
    if (pcm < 0) { perror("ace_pcm_open"); return 1; }
    int16_t buf[1024 * 2];
    long n;
    while ((n = mod_read(m, buf, 1024)) > 0)
        write(pcm, buf, (size_t)n * 4);
    close(pcm);
    mod_close(m);
    return 0;
}
```
