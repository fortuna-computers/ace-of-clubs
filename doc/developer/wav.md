# WAV reader

`<wav.h>` reads a WAV file, or a WAV in memory, and hands out 16-bit signed
interleaved frames at the file's own rate. It only reads: opening the sound
device (`ace_pcm_open`, see [ace/audio.h](ace/ace-audio.md)), pausing and showing the
position are the caller's. Its users are to be the `play` command
and the GUI player; games can use `wav_open_mem` for sound effects.

To read either WAV or MP3 with one interface, use [`<audiofile.h>`](audiofile.md), the usual entry.

## Using it

Add `ACE_WAV` (the library's one source) to the program's sources: `SOURCES` in
CMake, a prerequisite in make, as for [zlib](zlib.md). The header path is already
in the SDK's flags. The library is a static part of your program, not the kernel's
ABI. It allocates about 4.2 KB per open file and reads in 4 KB pieces, never the
whole file.
For `/sys` programs it is inside `libaudio.so.1` (`USES audio`, see
[audiofile.md](audiofile.md)); this single-format recipe stays static.

```c
typedef struct wav wav_t;
typedef struct {
    uint32_t rate;       // 8000..48000 Hz
    int      channels;   // 1 or 2, after narrowing (what wav_read gives)
    uint32_t frames;     // total frames
    int      src_bits;   // the file's: 8, 16, 24, 32
    bool     src_float;  // the file holds IEEE float samples
    int      src_channels; // the file's channel count
} wav_info_t;
```

## Functions

- `wav_t *wav_open(const char *path, wav_info_t *info)`: opens a file and reads its
  headers. `info` may be NULL. Returns NULL and sets `errno` (see Errors).
- `wav_t *wav_open_mem(const void *buf, size_t len, wav_info_t *info)`: the same
  for a WAV in memory. `buf` must stay valid until `wav_close`; it is not copied.
- `long wav_read(wav_t *w, int16_t *out, size_t nframes)`: reads up to `nframes`
  frames, `info.channels` samples each, into `out`. Returns the frames read, 0 at
  the end, -1 with `errno` on a read error. It returns fewer frames than asked only
  at the end of the data (a short count is not an error).
- `int wav_seek(wav_t *w, uint32_t frame)`: the next read starts at `frame`,
  clamped to `info.frames`. Seeking costs nothing until the next read.
- `uint32_t wav_tell(const wav_t *w)`: the frame the next read gives.
- `void wav_close(wav_t *w)`: closes the file and frees the reader; NULL is fine.

## What it accepts

PCM of 8, 16, 24 or 32 bits, IEEE float of 32 bits, and the "extensible" header
(`0xFFFE`) whose subformat is one of those (the rest of the GUID is not checked).
Rates from 8000 to 48000 Hz, so `info.rate` and `info.channels` always fit
`ace_pcm_open` (with 16 bits).

Every sample is converted to 16-bit signed, without dither:

| Source | Result |
|---|---|
| 8-bit (unsigned) | `(x - 128) << 8` |
| 16-bit | as is |
| 24-bit, 32-bit integer | the top 16 bits |
| float | clamped to [-1, 1], times 32767, truncated toward zero (NaN is 0) |

A file with more than 2 channels gives channels 0 and 1 only
(`src_channels` says how many there were).

The parser is lenient: unknown chunks are skipped (odd sizes are padded), chunks
after `data` are ignored, and a `data` size of 0, 0xFFFFFFFF or past the end of the
file means "up to the end of the file". Only whole frames count; a partial frame at
the end is dropped. A file cut short while open ends early rather than failing.

## Errors

`wav_open` and `wav_open_mem` return NULL with `errno`:

- `EINVAL`: not a WAV (no `RIFF`/`WAVE`), no `fmt ` or `data` chunk, `data` before
  `fmt `, `fmt ` shorter than 16 bytes, zero channels, or a block alignment that is
  not channels times bytes per sample.
- `ENOTSUP`: an encoding it does not read (ADPCM, 12-bit, 64-bit float...) or a rate
  outside 8000-48000 Hz.
- `ENOMEM`, and `open`'s and `read`'s own errors (`ENOENT`...).

## Example

Plays a file by writing its frames to a PCM stream. It needs `ACE_WAV` in the
build, so `make examples-test` does not compile it.

```c fragment
#include <stdio.h>
#include <unistd.h>
#include <ace/audio.h>
#include <wav.h>

int main(int argc, char **argv)
{
    wav_info_t info;
    wav_t *w = argc > 1 ? wav_open(argv[1], &info) : NULL;
    if (!w) { perror("wav_open"); return 1; }
    int pcm = ace_pcm_open(info.rate, 16, info.channels);
    if (pcm < 0) { perror("ace_pcm_open"); return 1; }
    int16_t buf[1024 * 2];
    long n;
    while ((n = wav_read(w, buf, 1024)) > 0)
        write(pcm, buf, (size_t)n * info.channels * 2);
    close(pcm);
    wav_close(w);
    return 0;
}
```
