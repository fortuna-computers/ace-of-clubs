# XM reader

`<xmfile.h>` reads a FastTracker 2 XM file (or one in memory), plays it with the
[libxm](https://github.com/Artefact2/libxm) replayer and hands out 16-bit signed
stereo frames at 44100 Hz, with the song's length and a seek. It has the same
shape as the [MOD](mod.md), [WAV](wav.md) and [MP3](mp3.md) readers and, like
them, only reads: opening the sound device (`ace_pcm_open`, see
[ace/audio.h](ace/ace-audio.md)), pausing and showing the position are the
caller's. Functions have the prefix `xmf_` (libxm's own header is `xm.h`).

libxm (Romain Dalmaso, WTFPL v2; `sdk/xm/src/`, unchanged, with `sdk/xm/LICENSE`
and `sdk/xm/README.ace`) mixes in floating point with linear interpolation and
volume ramping.

## Using it

Add `ACE_XM` (the library's four sources) to the program's sources: `SOURCES` in
CMake, a prerequisite in make, as for [zlib](zlib.md). The header paths are
already in the SDK's flags. The library is a static part of your program, not
the kernel's ABI. The sources build warning-free under `-Wall -Wextra`.
For `/sys` programs it is inside `libaudio.so.1` (`USES audio`, see
[audiofile.md](audiofile.md)); this single-format recipe stays static.

- **Several at once**: libxm keeps no global state, so a process can have any
  number of XMs open (the memory allows).
- **Memory**: the file is read, loaded into libxm's own memory (about the size of
  the samples as 16-bit, plus the patterns) and closed; nothing of the file is
  kept, and `xmf_open_mem`'s buffer is not kept either. A file over
  `XMF_MAX_BYTES` (8 MB) is refused.
- **Speed**: measured on the board with `xmsmoke`, about 0.8 microseconds per frame
  and channel: a song of 8 channels playing all of them at once takes 29 % of
  real time, 16 channels about 55 % (extrapolated), 32 channels (measured) 109 %, more than the time there is. Most
  songs are lighter than that (a channel at rest costs nothing).
  Mix and decode run in the caller's thread, so a program playing an XM next to
  other work should keep that in mind.

```c
#define XMF_RATE         44100
#define XMF_MAX_BYTES    (8u << 20)
#define XMF_HEADER_BYTES 60

typedef struct xmf xmf_t;
typedef struct {
    uint32_t rate;          // always 44100
    int      channels;      // always 2 (what xmf_read gives)
    uint32_t frames;        // song length in frames (one pass, no loop)
    int      xm_channels;   // the module's own channels, 1..32
    char     title[21];     // module name, trailing spaces cut
} xmf_info_t;
```

## Functions

- `int xmf_sniff(const void *header, size_t len)`: true if the first `len` bytes
  of a file (`XMF_HEADER_BYTES` are enough) are the header of an XM libxm plays:
  `Extended Module: ` at offset 0, `0x1A` at 37 and version 1.04. Touches no state.
- `xmf_t *xmf_open(const char *path, xmf_info_t *info)`: opens and loads a file.
  `info` may be NULL. Returns NULL and sets `errno` (see Errors).
- `xmf_t *xmf_open_mem(const void *buf, size_t len, xmf_info_t *info)`: the same
  for an XM in memory.
- `long xmf_read(xmf_t *x, int16_t *out, size_t nframes)`: reads up to `nframes`
  stereo frames (two `int16_t` each). Returns the frames read, 0 at the end of the
  song. It returns fewer frames than asked only at the end.
- `int xmf_seek(xmf_t *x, uint32_t frame)`: the next read starts at `frame`
  (clamped to `info.frames`). Returns 0.
- `uint32_t xmf_tell(const xmf_t *x)`: the frame the next read gives.
- `void xmf_close(xmf_t *x)`: frees the reader; NULL is fine.

## What it reads

XM files of version 1.04, 1 to 32 channels. (libxm also loads MOD and S3M; this
reader refuses them, as `<mod.h>` plays MODs.) The output is always 44100 Hz
stereo (the mixer's rate). Sound louder than full scale is clipped.

A file whose patterns or samples are cut short opens, and the missing data is
silent or empty (libxm reads past the end as zeros). A file cut inside its
header, or with a default BPM of 0, is refused.

## Length and seek

libxm cannot tell how long a song is, and its own seek is not reliable. The
reader plays the song once, silently, at 1000 Hz at open, until it jumps back to a
row it has already played, and scales that count to 44100 Hz: `frames` is within a
few milliseconds. The song does not loop: replay with `xmf_seek(x, 0)`. A song
over one hour is refused. The scan steps the song tick by tick without mixing, so opening is cheap: a
467 s song with 32 channels opened in 32 s before and takes about 6 s now.

`xmf_seek` restarts the song and plays it silently the same way up to `frame`
(30 s song, 8 channels: 0.4 s to the middle). The position is accurate to about
a millisecond.

## Errors

`xmf_open` and `xmf_open_mem` return NULL with `errno`:

- `EINVAL`: not an XM libxm plays (text, a MOD, a WAV, version other than 1.04),
  cut inside its header, or longer than one hour.
- `EFBIG`: the file is over `XMF_MAX_BYTES`.
- `ENOMEM`, and `open`'s and `read`'s own errors (`ENOENT`...).

## Example

Plays a file by writing its frames to a PCM stream. It needs `ACE_XM` in the
build, so `make examples-test` does not compile it.

```c fragment
#include <stdio.h>
#include <unistd.h>
#include <ace/audio.h>
#include <xmfile.h>

int main(int argc, char **argv)
{
    xmf_info_t info;
    xmf_t *x = argc > 1 ? xmf_open(argv[1], &info) : NULL;
    if (!x) { perror("xmf_open"); return 1; }
    int pcm = ace_pcm_open(info.rate, 16, info.channels);
    if (pcm < 0) { perror("ace_pcm_open"); return 1; }
    int16_t buf[1024 * 2];
    long n;
    while ((n = xmf_read(x, buf, 1024)) > 0)
        write(pcm, buf, (size_t)n * 4);
    close(pcm);
    xmf_close(x);
    return 0;
}
```
