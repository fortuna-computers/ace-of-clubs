# Audio file reader

`<audiofile.h>` reads a WAV or an MP3 file (or one in memory) through one interface:
16-bit signed interleaved frames at the file's own rate, the length and a seek. It
wraps the [WAV reader](wav.md) and the [MP3 reader](mp3.md), and is what `play` and
`player` use; use it when a program should take either format.

## Using it

Add `ACE_AUDIOFILE` (it brings both readers) to the program's sources: `SOURCES` in
CMake, a prerequisite in make. The header path is already in the SDK's flags. As the
MP3 decoder is linked in, give the calling thread 32 KB of stack (see [mp3.md](mp3.md)).

```c
typedef struct af af_t;
typedef enum { AF_WAV, AF_MP3 } af_type_t;
typedef struct {
    af_type_t type;
    uint32_t  rate;          // Hz
    int       channels;      // 1 or 2 (what af_read gives)
    uint32_t  frames;        // total frames; an MP3's may be an estimate
    bool      exact;         // false: frames is an estimate (MP3 without a frame count)
    int       src_bits;      // WAV only (0 for MP3)
    bool      src_float;     // WAV only
    int       src_channels;  // WAV: the file's; MP3: = channels
    int       kbps;          // MP3 only (0 for WAV)
} af_info_t;

af_t *af_open(const char *path, af_info_t *info);
af_t *af_open_mem(const void *buf, size_t len, af_info_t *info);
long af_read(af_t *a, int16_t *out, size_t nframes);
int af_seek(af_t *a, uint32_t frame);
uint32_t af_tell(const af_t *a);
void af_close(af_t *a);          // NULL is fine
```

## Finding the format

The first bytes decide, never the file name: `RIFF` (with `WAVE` at byte 8) is WAV;
`ID3` or an MPEG frame sync (`0xFF`, then a byte with its top three bits set) is MP3.
Anything else fails with `EINVAL`. A `RIFF` file that is not `WAVE` goes to the WAV
reader, which reports `EINVAL`. Other errors (`ENOENT`, `ENOTSUP`, `ENOMEM`...) are
those of the readers; see [wav.md](wav.md) and [mp3.md](mp3.md).

`af_read`, `af_seek`, `af_tell` and `af_close` behave as `wav_*` and `mp3_*` do; see
those pages. For an MP3 whose `exact` is false (no Xing/Info frame), `frames` is an
estimate from the file size: show the length with a `~`, and don't treat it as the end.
