# MP3 reader

`<mp3.h>` reads an MP3 file, or one in memory, and hands out 16-bit signed
interleaved frames at the file's own rate, with the length and a seek. It has the
same shape as the [WAV reader](wav.md) and, like it, only reads: opening the
sound device (`ace_pcm_open`, see [ace/audio.h](ace/ace-audio.md)), pausing and
showing the position are the caller's.

The decoder is [minimp3](https://github.com/lieff/minimp3) (lieff, CC0, public
domain; `sdk/mp3/minimp3.h`, unchanged), built for Layer III only, 16-bit output,
no SIMD.

To read either format with one interface, use [`<audiofile.h>`](audiofile.md), the usual entry.

## Using it

Add `ACE_MP3` (the library's one source) to the program's sources: `SOURCES` in
CMake, a prerequisite in make, as for [zlib](zlib.md). The header path is already
in the SDK's flags. The library is a static part of your program, not the kernel's
ABI.
For `/sys` programs it is inside `libaudio.so.1` (`USES audio`, see
[audiofile.md](audiofile.md)); this single-format recipe stays static.

- **Stack**: decoding a frame needs about 18 KB of stack (measured on the board:
  17.5 KB). Give the thread that calls `mp3_read` and `mp3_seek` 32 KB.
- **Memory**: about 27 KB per open file (decoder state, a 16 KB read buffer, one
  decoded frame). The file is read in 16 KB pieces, never whole.
- **Speed**: 2.4 ms per mono frame at 64 kbps and 3 ms per stereo frame at
  128 kbps, about nine times real time.

```c
typedef struct mp3 mp3_t;
typedef struct {
    uint32_t rate;      // 8000..48000 Hz (from the first frame)
    int      channels;  // 1 or 2
    uint32_t frames;    // total frames (samples per channel)
    int      kbps;      // average bitrate
    bool     vbr;       // a Xing header (not "Info") was found
    bool     exact;     // frames came from a Xing/Info frame count
} mp3_info_t;
```

## Functions

- `mp3_t *mp3_open(const char *path, mp3_info_t *info)`: opens a file and finds
  its first frame. `info` may be NULL. Returns NULL and sets `errno` (see Errors).
- `mp3_t *mp3_open_mem(const void *buf, size_t len, mp3_info_t *info)`: the same
  for an MP3 in memory. `buf` must stay valid until `mp3_close`; it is not copied.
- `long mp3_read(mp3_t *m, int16_t *out, size_t nframes)`: reads up to `nframes`
  frames, `info.channels` samples each, into `out`. Returns the frames read, 0 at
  the end, -1 with `errno` on a read error. It returns fewer frames than asked
  only at the end of the data.
- `int mp3_seek(mp3_t *m, uint32_t frame)`: the next read starts at about `frame`
  (clamped to `info.frames`). 0, or -1 with `errno`.
- `uint32_t mp3_tell(const mp3_t *m)`: the frame the next read gives (frames
  delivered since the last seek).
- `void mp3_close(mp3_t *m)`: closes the file and frees the reader; NULL is fine.

## What it reads

MPEG-1, MPEG-2 and MPEG-2.5 Layer III (8000 to 48000 Hz), mono, stereo and joint
stereo. Layers I and II are not decoded. The output is whatever the first frame
says; a frame whose channel count differs later in the stream is skipped.

- **Tags**: an ID3v2 tag at the start, and an ID3v1 or APEv2 tag at the end, are
  skipped (never fed to the decoder). Their text is not read.
- **Junk**: bytes that are not a frame are skipped. A file cut in the middle of a
  frame plays its whole frames and ends without an error.
- **Gapless**: the encoder delay and padding are not trimmed, so a song has a few
  tens of milliseconds of silence at each end.

## Length and seek

With a Xing or LAME `Info` header in the first frame (most encoders write one),
`frames` is the header's frame count times the frame size (1152 samples for
MPEG-1, 576 for MPEG-2 and 2.5) and `exact` is true. The header's frame is not
audio and is not delivered. Without one, `frames` is estimated from the file size
and the first frame's bitrate, which is right for constant bitrate files and off
for variable ones; `exact` is false. `kbps` is the average from the header's byte
count when there is one.

`mp3_seek` uses the header's 100-entry table of contents when it has one (VBR
files), and a proportional position in the file otherwise. The decoder needs the
previous frames' data to decode a frame, so a seek starts three frames early and
drops what cannot be decoded: the position is right to within a couple of MP3
frames (about 50 ms), and seeking costs one read of the file. Seeking to 0 is
exact.

## Errors

`mp3_open` and `mp3_open_mem` return NULL with `errno`:

- `EINVAL`: no MPEG Layer III frame in the first 64 KB after the ID3v2 tag (not an
  MP3, a WAV, text, an empty buffer).
- `ENOMEM`, and `open`'s and `read`'s own errors (`ENOENT`...).

## Example

Plays a file by writing its frames to a PCM stream. It needs `ACE_MP3` in the
build, so `make examples-test` does not compile it.

```c fragment
#include <stdio.h>
#include <unistd.h>
#include <ace/audio.h>
#include <mp3.h>

int main(int argc, char **argv)
{
    mp3_info_t info;
    mp3_t *m = argc > 1 ? mp3_open(argv[1], &info) : NULL;
    if (!m) { perror("mp3_open"); return 1; }
    int pcm = ace_pcm_open(info.rate, 16, info.channels);
    if (pcm < 0) { perror("ace_pcm_open"); return 1; }
    int16_t buf[1152 * 2];
    long n;
    while ((n = mp3_read(m, buf, 1152)) > 0)
        write(pcm, buf, (size_t)n * info.channels * 2);
    close(pcm);
    mp3_close(m);
    return 0;
}
```
