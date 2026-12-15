# Plan: MOD reader library `<mod.h>` (11.12a)

One DEVELOP session, one commit. Needs 11.11b (`sdk/mp3/`, the newest
reader: model for shape, build glue, tests and doc page). If it is
missing, stop.

## Goal

A reader that opens a ProTracker `.mod` file (or one in memory), plays it
with the vendored micromod replayer, and hands out 16-bit signed stereo
frames at 44100 Hz, with an exact length and seek: the same shape as
`<wav.h>` and `<mp3.h>`, so 11.12b can put it behind `<audiofile.h>`.

## Decisions

- `.claude/modules/apps/player.md`: "MOD playback (11.12)" (micromod,
  one MOD per process, memory, formats, song end, seek, panning) and
  "WAV playback (11.10)" (the reader shape).
- `sdk/mod/mod.h`:
  ```c
  typedef struct mod mod_t;
  typedef struct {
      uint32_t rate;          // always 44100
      int      channels;      // always 2 (what mod_read gives)
      uint32_t frames;        // song length in frames, exact
      int      mod_channels;  // the module's own channels, 1..32
      char     title[21];     // song name, NUL-terminated, trailing spaces cut
  } mod_info_t;
  // Errors (-1/NULL and errno): ENOENT etc. from open; EINVAL not a MOD
  // micromod accepts (no known signature at 1080, or micromod_initialise
  // fails); EFBIG over MOD_MAX_BYTES; EBUSY another MOD is open in this
  // process; ENOMEM.
  mod_t *mod_open(const char *path, mod_info_t *info);
  // buf must stay valid until mod_close; not copied.
  mod_t *mod_open_mem(const void *buf, size_t len, mod_info_t *info);
  // Up to nframes stereo frames into out (2*nframes int16_t); 0 at the end.
  long mod_read(mod_t *m, int16_t *out, size_t nframes);
  // Clamped to frames; lands on the tick boundary at or before frame.
  int mod_seek(mod_t *m, uint32_t frame);
  uint32_t mod_tell(const mod_t *m);
  void mod_close(mod_t *m);   // NULL is fine
  ```
  `#define MOD_MAX_BYTES (4u << 20)`, `#define MOD_RATE 44100`.
- **Vendoring:** `micromod.c`, `micromod.h` from
  github.com/martincameron/micromod (the `micromod-c/` folder), unchanged,
  plus its license as `sdk/mod/LICENSE` (check it is BSD-3; if not, stop
  and ask Andre). Note the upstream commit hash in the commit message and
  in a comment at the top of `mod.c`.
- **micromod's API** (from memory; read the fetched header and follow it
  where it differs): `micromod_calculate_mod_file_len(signed char *header)`
  (needs 1084 bytes; length or -1 for an unknown signature),
  `micromod_initialise(signed char *data, long rate)` (0 or negative),
  `micromod_get_string(0, buf)` (song name), `micromod_calculate_song_duration()`
  (frames; leaves the song at position 0), `micromod_set_position(order)`,
  `micromod_get_audio(short *out, long frames)` (check whether it clears
  `out` or adds into it; clear first if it adds).
- **`mod.c` includes `micromod.c`** (`#include "micromod.c"`, and
  `micromod.c` is not compiled on its own) so `mod_seek` can call its
  static tick code. A comment says why. Seek: `micromod_set_position(0)`,
  then the same loop as `micromod_calculate_song_duration` (add the tick's
  length, step a tick) while the next tick still ends at or before
  `frame`; `pos` = the frames summed. Check in the source that
  `micromod_get_audio` then starts at that tick's beginning (its in-tick
  offset reset by the position change); if not, reset it in `mod.c`.
- **One instance:** a static `mod_t *open_mod`; `mod_open*` while set →
  `EBUSY`; `mod_close` clears it.
- **File loading:** `open`, read 1084 bytes, `micromod_calculate_mod_file_len`
  (-1 → `EINVAL`, > `MOD_MAX_BYTES` → `EFBIG`), `malloc` that length, read
  the file into it. A file shorter than the computed length but holding
  the whole header and patterns (truncated sample data, common in MODs
  found online) is padded with zeros (provisional: OPEN_QUESTIONS "MOD
  truncated samples"); shorter than that → `EINVAL`. `mod_open_mem`
  never pads: shorter than computed → `EINVAL`.
- **Reading:** `mod_read` gives `min(nframes, frames - pos)` frames from
  `micromod_get_audio`, so the song stops at micromod's end (no loop: a
  caller loops by `mod_seek(m, 0)`). Gain: micromod's default; check with
  a 4-channel test that it does not clip, else note it.
- **Panning:** read how micromod pans. If channels are hard left/right,
  blend after each read: `l' = (3*l + r) / 4`, `r' = (3*r + l) / 4`. If it
  already softens, nothing.
- Build glue as `ACE_MP3`: `ACE_MOD := $(ACE_SDK)/mod/mod.c` in
  `sdk/ace.mk`, the same in `sdk/ace-program.cmake`; include dir; header
  list; `sdk/README.md`'s libraries (with the license).

## Steps

1. Fetch and vendor micromod (curl from raw.githubusercontent.com; no new
   tool). Read `micromod.c` for the API points above (clear/add, panning,
   in-tick offset, rate limits).
2. `sdk/mod/mod.[ch]` (~200 lines), build glue.
3. Fixtures: `sdk/mod/test/make_mod.py` (host Python 3, standard library
   only, checked in; writes the files below, which are committed). Each
   MOD: 20-byte name, 31 sample headers (sample 1: a 32-byte looped square
   wave at volume 64, the rest empty), order list, `M.K.` (or the stated
   signature), patterns, sample data.
   - `tone.mod`: 1 order, 1 pattern; ch 1 row 0 plays sample 1 at period
     214 (C-3); row 15 has `D00` (pattern break), so the song is 16 rows.
   - `speed.mod`: as `tone.mod`, row 0 also `F03` (speed 3) on ch 2 and
     row 8 `F96` (tempo 150) on ch 3.
   - `jump.mod`: orders 0, 1 → patterns 0, 1; pattern 1 row 7 `B00` (back
     to order 0: the song ends there).
   - `six.mod`: `6CHN`, 6 channels, a note on ch 6.
   - `trunc.mod`: `tone.mod` minus its last 8 bytes of sample data.
   Copy `tone.mod` to `programs/tests/tone.mod` too (installed like
   `tone.mp3`; 11.12b's `audio.t` plays it).
4. Host tests `sdk/mod/test/test_mod.c` in `test/host.mk`.
5. Docs: `doc/developer/mod.md` (model: `doc/developer/mp3.md`; read
   `.claude/DOCUMENTATION.md`): API, formats, the song end, seek precision,
   one MOD per process, memory, the 4 MB limit, CPU cost (no number
   needed); linked from `doc/developer/README.md` and `doc/README.md`'s
   tree next to mp3. `.claude/modules/apps/player.md` Code map: `sdk/mod/`.
6. `make test`, build. Commit ("Audio: 11.12a MOD reader sdk/mod
   (micromod)"), delete this plan, mark 11.12a done in `TASKS.md`. Push.

## Tests (host)

Tick length at 44100 Hz is `44100 * 5 / (2 * tempo)` frames (882 at the
default tempo 125); a row is `speed` ticks (default 6). Compute the
expected lengths from that; if micromod disagrees by its own rounding,
follow micromod and say so in a comment.
- `tone.mod`: info rate 44100, channels 2, `mod_channels` 4, title as
  written, frames = 16 rows × 6 × 882 = 84672; reading in odd-sized
  pieces gives exactly that many, then 0; the output is not all zero
  (a note plays) and has no sample at ±32767.
- `speed.mod`: frames = 8 rows × 3 × 882 + 8 rows × 3 × 735.
- `jump.mod`: frames = (64 + 8) rows × 6 × 882.
- `six.mod`: `mod_channels` 6.
- `trunc.mod` by `mod_open` (temp file): opens, same frames as `tone.mod`;
  by `mod_open_mem`: `EINVAL`.
- Not a MOD: text, a 1084-byte zero buffer, a WAV → `EINVAL`; a header
  claiming over 4 MB of samples → `EFBIG`; missing file → `ENOENT`.
- Second open while one is open → `EBUSY`; after `mod_close`, opens again.
- Seek: to 0, to the middle (tell is a tick boundary ≤ target and > target
  − 882), past the end (clamped, next read 0); the frames read after a
  seek to X equal the frames read from 0 and skipped to X when X is a
  tick boundary (compare buffers).
- `mod_close(NULL)` is fine.

## Open

- OPEN_QUESTIONS "MOD truncated samples" (zero padding).
