# Plan: WAV reader library `sdk/wav/` (11.10a)

One DEVELOP session, one commit. Needs nothing beyond the SDK as it is (no
audio calls: the library only reads files), so it can be built before the
audio tasks.

## Goal

A small pure-C library that opens a WAV file (or a WAV in memory) and hands
out 16-bit signed interleaved frames, mono or stereo, at the file's rate,
with seek. Used next by `play` (11.10b), `player` (11.10c) and later games.

## Decisions

- `.claude/modules/apps/player.md`: "WAV playback (11.10)" (formats,
  leniency, why reader only).
- What the code needs beyond the entry, `sdk/wav/wav.h`:
  ```c
  typedef struct wav wav_t;
  typedef struct {
      uint32_t rate;      // 8000..48000 Hz
      int      channels;  // 1 or 2, after narrowing (what wav_read gives)
      uint32_t frames;    // total frames (from the data size, or the file's end)
      int      src_bits;  // the file's: 8, 16, 24, 32
      bool     src_float; // the file holds IEEE float samples
      int      src_channels; // the file's channel count (1..)
  } wav_info_t;
  // NULL and errno: EINVAL not a WAV / malformed, ENOTSUP an encoding or
  // rate it can't read, ENOMEM, or open/read's own errors.
  wav_t *wav_open(const char *path, wav_info_t *info);
  // buf must stay valid until wav_close; not copied.
  wav_t *wav_open_mem(const void *buf, size_t len, wav_info_t *info);
  // Up to nframes frames (channels int16_t each) into out. Frames read,
  // 0 at the end, -1 and errno (a read error).
  long wav_read(wav_t *w, int16_t *out, size_t nframes);
  // To frame (clamped to info.frames). 0, or -1 and errno.
  int wav_seek(wav_t *w, uint32_t frame);
  // The next frame wav_read gives.
  uint32_t wav_tell(const wav_t *w);
  void wav_close(wav_t *w);   // NULL is fine
  ```
- Parsing: `RIFF` size `WAVE`, then chunks (4-byte id, LE 32-bit size,
  padded to even). `fmt ` (size >= 16): format tag 1 (PCM), 3 (IEEE float)
  or 0xFFFE (extensible: the subformat GUID's first two bytes give 1 or 3;
  the rest of the GUID is not checked). PCM bits 8/16/24/32, float bits 32
  only; anything else `ENOTSUP`. `block_align` must be
  `src_channels * bits/8`, else `EINVAL`. Channels 0 → `EINVAL`. `data`
  before `fmt `, no `data`, or no `RIFF`/`WAVE` → `EINVAL`. A `data` size of
  0, 0xFFFFFFFF or past the end of the file → the frames up to the end
  (whole frames only). Chunks after `data` are ignored.
- Conversion per sample: 8-bit `(x - 128) << 8`; 16-bit as is; 24-bit and
  32-bit integer: the top 16 bits (arithmetic shift, no dither); float:
  clamp to [-1, 1], `x * 32767`, rounded toward zero. Frames with more than
  2 channels keep channels 0 and 1.
- File I/O: `open`/`read`/`lseek`, a 4 KB read buffer inside `wav_t`
  (malloc'd with it); `wav_read` fills it as needed, converts into `out`.
  The memory variant reads straight from `buf`. Both behind one small
  internal "source" (two functions: read at offset), so the parser and the
  converter are shared and the host tests can use memory only plus one
  file test through a temp file.

## Steps

1. `sdk/wav/wav.h` (the comments above), `sdk/wav/wav.c` (parser,
   converter, file and memory sources). Keep it under ~350 lines.
2. Build glue: `ACE_WAV := $(ACE_SDK)/wav/wav.c` in `sdk/ace.mk` next to
   `ACE_ZLIB`, `-I $(ACE_SDK)/wav` in its include line (`sdk/ace.mk:40`);
   the same in `sdk/ace-program.cmake` (`file(GLOB ACE_WAV ...)`, like
   `ACE_ZLIB` at line 77) and its include dirs; the header in the SDK's
   header list (`sdk/ace.mk:78`). Check `sdk/README.md` lists the SDK's
   libraries and add it.
3. Host tests `sdk/wav/test/test_wav.c`, registered in `test/host.mk` like
   `test_zlib` (`test/host.mk:393`). A helper builds WAVs in memory
   (header fields as parameters).
4. Docs: `doc/developer/wav.md` (model: `doc/developer/zlib.md`): the API,
   formats, conversion, leniency, errors, a short example that reads a file
   and writes its frames to an `ace_pcm_open` fd (mark it as needing 11.3c
   if `ace_pcm_open` is not in the tree; then leave it out of
   `make examples-test`). Link it from `doc/developer/README.md` and
   `doc/README.md`'s tree, next to zlib.
5. `.claude/modules/apps/player.md`: fill the Code map (`sdk/wav/wav.h`,
   `wav.c`, `test/test_wav.c`). `.claude/COVERAGE.md`: host-tested only.
6. `make test` (in `kernel/`) and `make test-sdk` if it builds SDK
   examples. Commit ("SDK: 11.10a WAV reader library sdk/wav"), delete
   this plan, mark 11.10a done in `TASKS.md` (move to Part 2 when all of
   11.10 is done). Push.

## Tests (host)

- 16-bit stereo 44100: info right, frames equal the input; `wav_read` in
  odd sizes (1, 7, 1000 frames) gives the same stream.
- 8-bit mono: 0 → -32768, 128 → 0, 255 → 32512.
- 24-bit: 0x7FFFFF → 32767, 0x800000 → -32768, 0x000100 → 0x0001.
- 32-bit integer and 32-bit float (1.0 → 32767, -1.0 → -32767, 2.0 clamps,
  0.5 → 16383); extensible with the PCM and float subformats.
- 6 channels → channels 0 and 1 only, `info.channels` 2, `src_channels` 6.
- Unknown chunk before `fmt `, odd-sized chunk (padding), `LIST` after
  `data`: all skipped.
- `data` size 0xFFFFFFFF, 0, and larger than the buffer: frames up to the
  end, a trailing partial frame dropped.
- Errors: not RIFF, RIFF but not WAVE, no `fmt `, `data` before `fmt `,
  `fmt ` shorter than 16, channels 0, bad `block_align` → `EINVAL`; tag 2
  (ADPCM), 12-bit PCM, 64-bit float, rate 7999 and 48001 → `ENOTSUP`.
- `wav_seek` to 0, middle, past the end (clamped; next read 0);
  `wav_tell` follows reads and seeks.
- One file test: write a WAV to a temp file, `wav_open` it, read across
  several 4 KB refills (> 4 KB of data), seek back and reread.
- `wav_open` of a missing file → `ENOENT`.

## Open

Nothing.
