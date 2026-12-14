# Plan: MP3 reader library `<mp3.h>` (11.11b)

One DEVELOP session, one commit. Needs 11.11a (`sdk/mp3/minimp3.h`
vendored, numbers in its commit message: read them with
`git log --grep 11.11a`) and 11.10a (`sdk/wav/`, as the model for shape,
build glue and tests). If either is missing, stop.

## Goal

A pure-C reader that opens an MP3 file (or one in memory) and hands out
16-bit signed interleaved frames, mono or stereo, at the file's rate, with
length and seek: the same shape as `<wav.h>`, so 11.11c can put both
behind `<audiofile.h>`.

## Decisions

- `.claude/modules/apps/player.md`: "MP3 playback (11.11)" (decoder,
  length, seek, tags, stack) and "WAV playback (11.10)" (the reader shape).
- What the code needs beyond the entry, `sdk/mp3/mp3.h`:
  ```c
  typedef struct mp3 mp3_t;
  typedef struct {
      uint32_t rate;      // 8000..48000 Hz (from the first frame)
      int      channels;  // 1 or 2
      uint32_t frames;    // total frames (samples per channel): exact with
                          // a Xing/Info header, else estimated (CBR)
      int      kbps;      // average bitrate: Xing bytes*8/duration, else
                          // the first frame's
      bool     vbr;       // a Xing header (not "Info") was found
      bool     exact;     // frames came from a Xing/Info frame count
  } mp3_info_t;
  // NULL and errno: EINVAL no MPEG Layer III frame in the first 64 KB after
  // an ID3v2 tag, ENOMEM, or open/read's own errors.
  mp3_t *mp3_open(const char *path, mp3_info_t *info);
  mp3_t *mp3_open_mem(const void *buf, size_t len, mp3_info_t *info);
  long mp3_read(mp3_t *m, int16_t *out, size_t nframes); // as wav_read
  int mp3_seek(mp3_t *m, uint32_t frame);  // clamped; 0 or -1 and errno
  uint32_t mp3_tell(const mp3_t *m);
  void mp3_close(mp3_t *m);
  ```
- Structure (`sdk/mp3/mp3.c`, keep under ~400 lines; the one file that
  defines `MINIMP3_IMPLEMENTATION`, `MINIMP3_ONLY_MP3`, `MINIMP3_NO_SIMD`):
  - A "source" like `wav.c`'s (read at offset; file or memory).
  - `mp3_t` (malloc'd): `mp3dec_t`, a 16 KB input buffer with fill/used
    indexes, a PCM buffer of `MINIMP3_MAX_SAMPLES_PER_FRAME` int16 with
    the undelivered rest (`mp3_read` may ask for fewer frames than one
    MP3 frame holds), the data range `[start, end)` and the position.
  - Data range: `start` after an ID3v2 tag (`"ID3"`, 10-byte header,
    syncsafe size, +10 more if the footer flag is set); `end` before a
    trailing ID3v1 (`"TAG"` 128 bytes before the end) and an APE tag
    (`"APETAGEX"` footer 32 bytes before the end or before ID3v1, its
    size field).
  - Open: fill the buffer from `start`, call `mp3dec_decode_frame` until
    it returns samples (minimp3 itself checks for consecutive valid
    headers); within 64 KB, else `EINVAL`. From that first frame: rate,
    channels, kbps. Look in that frame's bytes for `"Xing"` or `"Info"`
    at the side-info offset (MPEG-1: 36 bytes stereo / 21 mono from the
    frame start; MPEG-2/2.5: 21 / 13); flags: frames (bit 0), bytes
    (bit 1), TOC (bit 2, 100 bytes). With a frame count: `frames =
    count * samples_per_frame` (1152 MPEG-1, 576 MPEG-2/2.5), `exact`.
    The Xing frame itself is silent metadata: do not deliver its samples
    (minimp3 returns 0 samples for it; check, and skip it if not).
    Without: `frames = (end - first_frame) * 8 / (kbps * 1000) * rate`
    (64-bit math). Then rewind to the first audio frame.
  - Read: decode frames into the PCM buffer, copy out; minimp3 skipping
    junk is not an error; `0` at `end`; position counts delivered frames.
  - Seek: target fraction `p = frame / frames`. With a TOC:
    `byte = first + toc[floor(p*100)]/256 * xing_bytes` (linear between
    entries, as the Xing spec suggests); else `first + p * (end - first)`.
    Refill from that byte, `mp3dec_init`, decode and discard one frame
    (bit reservoir), set the position to `frame`. Past the end → position
    `frames`, next read 0.
- Build glue as `ACE_WAV` (11.10a): `ACE_MP3 := $(ACE_SDK)/mp3/mp3.c` in
  `sdk/ace.mk`, `file(GLOB ...)` in `sdk/ace-program.cmake`, include dir,
  header list, `sdk/README.md`'s libraries. Note in both the 32 KB stack
  (or the number 11.11a measured plus a margin).
- Host build: minimp3 compiles for x86 with the same defines; the host
  tests check structure and our wrapper, not bit-exact audio.

## Steps

1. `sdk/mp3/mp3.h`, `sdk/mp3/mp3.c` as above; build glue.
2. Fixtures in `sdk/mp3/test/` (each ≤ 10 KB), made by
   `sdk/mp3/test/make_fixtures.sh` (checked in, run once by hand with the
   host's ffmpeg; the commands in the script):
   - `cbr_stereo.mp3`: 0.5 s 1 kHz sine, 44100 Hz stereo, 128 kbps CBR,
     `-write_xing 0` (no Xing: estimated length).
   - `cbr_info.mp3`: the same with the default LAME `Info` header.
   - `vbr_xing.mp3`: 0.5 s, 44100 Hz mono, `-q:a 4` (VBR, Xing + TOC).
   - `mpeg2.mp3`: 0.5 s, 22050 Hz mono, 32 kbps (MPEG-2, 576-sample
     frames).
   - `id3.mp3`: `cbr_info.mp3` with an ID3v2 title and ID3v1
     (`-id3v2_version 3 -write_id3v1 1 -metadata title=Test`).
3. Host tests `sdk/mp3/test/test_mp3.c` in `test/host.mk` like
   `test_wav` (read fixtures with a path relative to the test, as other
   host tests that read files do; grep `test/host.mk` for one).
4. Docs: `doc/developer/mp3.md` (model: `doc/developer/wav.md`): API,
   what's decoded (MPEG-1/2/2.5 Layer III), length exact vs. estimated,
   seek accuracy, tags skipped, errors, the stack requirement, the
   license and where minimp3 comes from. Link it from
   `doc/developer/README.md` and `doc/README.md`'s tree, next to wav.
5. `.claude/modules/apps/player.md` Code map: `sdk/mp3/` files.
   `.claude/COVERAGE.md`: host-tested; the board decode is `mp3smoke`.
6. `make test`. Commit ("SDK: 11.11b MP3 reader library sdk/mp3"),
   delete this plan, mark 11.11b done in `TASKS.md`. Push.

## Tests (host)

- `cbr_info.mp3`: rate 44100, channels 2, `exact`, not `vbr`, kbps 128,
  frames = Info count × 1152; reading to the end delivers exactly
  `frames` frames (Info frame not delivered); the samples are not all
  zero and peak near the sine's level (> 8000).
- `cbr_stereo.mp3`: `exact` false, frames within ±2 MP3 frames (±2304)
  of the decoded total.
- `vbr_xing.mp3`: `vbr`, `exact`, channels 1.
- `mpeg2.mp3`: rate 22050, frames a multiple of 576.
- `id3.mp3`: opens (tag skipped), same frames as `cbr_info.mp3`; the
  ID3v1 bytes are not fed to the decoder (frames delivered equal `frames`).
- `mp3_read` in odd sizes (1, 7, 1000) gives the same stream as one big
  read.
- Seek: to 0 then read equals the start; to the middle, `mp3_tell` is the
  target and the next 1152 frames are not all zero; past the end clamps,
  next read 0; seek in `vbr_xing.mp3` (TOC path) and `cbr_stereo.mp3`
  (proportional path).
- `mp3_open_mem` on each fixture gives the same info as `mp3_open`.
- Errors: a WAV header, `hello.txt`-like text, 64 KB of zeros, an empty
  buffer → `EINVAL`; a missing file → `ENOENT`; truncated file (cut in
  the middle of a frame) plays the whole frames and ends without error.

## Open

Nothing new (ID3 titles and gapless trimming: player.md "Open").
