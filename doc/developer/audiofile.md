# Audio file reader

`<audiofile.h>` reads a WAV, MP3, XM or MOD file (or one in memory) through one interface:
16-bit signed interleaved frames at the file's own rate, the length and a seek. It
wraps the [WAV reader](wav.md) the [MP3 reader](mp3.md) and the [MOD reader](mod.md) and the [XM reader](xm.md), and is what `play` and
`player` use; use it when a program should take either format.

## Using it

Use the shared library `libaudio.so.1` (all four readers): `USES audio` in CMake,
`ACE_USES = audio` in make. To link a private copy instead, add `ACE_AUDIOFILE` to the
program's sources: `SOURCES` in CMake, a prerequisite in make. The header path is
already in the SDK's flags. As the
MP3 decoder is linked in, give the calling thread 32 KB of stack (see [mp3.md](mp3.md)).

```c
typedef struct af af_t;
typedef enum { AF_WAV, AF_MP3, AF_MOD, AF_XM } af_type_t;
typedef struct {
    af_type_t type;
    uint32_t  rate;          // Hz
    int       channels;      // 1 or 2 (what af_read gives)
    uint32_t  frames;        // total frames; an MP3's may be an estimate
    bool      exact;         // false: frames is an estimate (MP3 without a frame count); WAV and MOD: true; XM: false (within a few ms)
    int       src_bits;      // WAV only (0 for MP3)
    bool      src_float;     // WAV only
    int       src_channels;  // WAV: the file's; MP3: = channels
    int       kbps;          // MP3 only (0 otherwise)
    int       mod_channels;  // MOD and XM: the module's own channels (1..16, 1..32); else 0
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
a file of at least 1084 bytes with a signature the MOD reader knows at offset 1080 is MOD
(`rate` 44100, `channels` 2, `exact` true, `mod_channels` the module's, `src_*` and `kbps` 0);
`Extended Module: ` at byte 0 (a version 1.04 header, see [xm.md](xm.md)) is XM (`rate` 44100,
`channels` 2, `exact` false, `mod_channels` the module's); `ID3` or an MPEG frame sync (`0xFF`, then a byte with its top three bits set) is MP3.
Anything else fails with `EINVAL`. A `RIFF` file that is not `WAVE` goes to the WAV
reader, which reports `EINVAL`. Other errors (`ENOENT`, `ENOTSUP`, `ENOMEM`...) are
those of the readers; see [wav.md](wav.md), [mp3.md](mp3.md), [mod.md](mod.md) and [xm.md](xm.md).
One MOD can be open per process: a second `af_open` of a MOD fails with `EBUSY` until the first is
closed (XMs have no such limit). A MOD seek lands on the tick at or before the frame (`af_tell` says
where); an XM seek is within about a millisecond.

`af_read`, `af_seek`, `af_tell` and `af_close` behave as `wav_*` and `mp3_*` do; see
those pages. For an MP3 whose `exact` is false (no Xing/Info frame), `frames` is an
estimate from the file size: show the length with a `~`, and don't treat it as the end.
