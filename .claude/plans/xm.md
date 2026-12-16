# 16.39c, 16.39d: XM playback (libxm)

Goal: play FastTracker 2 `.xm` modules in `play`, `player`, Files and game
music, through a new `<xm.h>` reader built on the vendored **libxm**, beside
micromod's `<mod.h>`.

Decisions: `modules/apps/player.md`, "XM playback (16.39)". Follow the MOD
reader's pattern throughout (`sdk/mod/`, player.md "MOD playback (11.12)").

## libxm facts (checked 2026-12-15 on GitHub, Artefact2/libxm)

- WTFPL v2. Default branch `master`, commit f39f47cbd5738e996483a1dcb2283ac6f7038b7c
  (2026-11-19); the only tag, v0.2 (2017), is old: vendor the commit.
- Sources `src/xm.c load.c play.c analyze.c xm_internal.h xm.h.in` (CMake
  configures `xm.h.in` into `xm.h`: substitute it by hand into a checked-in
  `xm.h`, noted in `README.ace`). Skip `analyze.c` if nothing needs it.
- No allocation: `xm_prescan_module(data, len, &p)` → `xm_size_for_context(&p)`
  → caller's pool → `xm_create_context(pool, &p, data, len)`; free the pool.
  The context holds converted samples and patterns (≈ 1-2× the sample bytes
  with int16 samples). Check whether it keeps pointers into `data`; if so the
  file buffer lives until close.
- `xm_generate_samples(ctx, float *out, uint16_t n)`: interleaved L,R float.
  `xm_set_sample_rate`, `xm_set_max_loop_count`, `xm_get_loop_count`,
  `xm_get_position(..., &samples)`, `xm_reset_context`,
  `xm_get_module_name`, `xm_get_number_of_channels`. No length call; its
  `xm_seek` is "broken by design" (header): not used.
- Build defines (CMake options become `#define`s in `xm.h`): `XM_SAMPLE_TYPE`
  int16_t, `XM_SAMPLE_RATE` 0 (runtime), `XM_LINEAR_INTERPOLATION` 1,
  `XM_RAMPING` 1, `XM_VERBOSE` 0, `XM_STRINGS` 1, `XM_TIMING_FUNCTIONS` 0,
  `XM_MUTING_FUNCTIONS` 0, `XM_LOOPING_TYPE` 2, `XM_PANNING_TYPE` 8,
  `XM_MICROSTEP_BITS` 12. C23: our flags are already `-std=gnu23`
  (`sdk/ace.mk:39`, `sdk/ace-program.cmake:52`).
- **Toolchain gaps (checked):** GCC 15.2 has `<stdckdint.h>` but no
  `<stdbit.h>` (newlib lacks it): add `sdk/xm/compat/stdbit.h` with only the
  functions libxm uses (`__builtin_clz`/`ctz`). Programs may call only
  `sdk/symbols.txt`'s functions, which have `pow`, `exp`, `floor` but no
  float variants (`log2f`, `powf`, ...): `sdk/xm/compat/xm_math.h`,
  force-included for libxm's files, maps each float call libxm uses to an
  exported double one (OPEN_QUESTIONS "XM (16.39)"). `check_program.cmake`
  catches a missed one at link time.

## 16.39c: vendor libxm, `<xm.h>` reader (M)

1. **Smoke first.** Vendor into `sdk/xm/` (upstream files unchanged, `LICENSE`
   = COPYING, `README.ace` with the commit, the hand-made `xm.h`, the compat
   headers). Build a throwaway `/sys/tests/xmsmoke` (like `mp3smoke`,
   `programs/tests/mp3smoke/`): load a file, generate 10 s, log ms per
   256-frame block and the pool size. Andre puts a public-domain XM on the SD
   card (Claude may download one: memory "Public domain assets"; keep it out
   of ROM and git). **Stop and report** if it does not build or a block costs
   more than ~25 % of its 5.8 ms; otherwise go on (the smoke stays as a test
   program, like `mp3smoke`).
2. The reader: **`<xmfile.h>`** / `sdk/xm/xmfile.c`, prefix `xmf_` (libxm's
   own header is already `xm.h`), the shape of `<mod.h>`:
   ```c
   #define XMF_RATE      44100
   #define XMF_MAX_BYTES (8u << 20)          // larger files: EFBIG
   #define XMF_HEADER_BYTES 60
   typedef struct xmf xmf_t;
   typedef struct {
       uint32_t rate;          // always XMF_RATE
       int      channels;      // always 2
       uint32_t frames;        // song length in frames, exact (one pass, no loop)
       int      xm_channels;   // the module's own channels, 1..32 (libxm's limit)
       char     title[21];     // module name, trailing spaces cut
   } xmf_info_t;
   int     xmf_sniff(const void *header, size_t len);  // "Extended Module: " at 0
   xmf_t  *xmf_open(const char *path, xmf_info_t *info);
   xmf_t  *xmf_open_mem(const void *buf, size_t len, xmf_info_t *info); // buf not copied
   long    xmf_read(xmf_t *x, int16_t *out, size_t nframes);  // 0 at the end
   int     xmf_seek(xmf_t *x, uint32_t frame);  // clamped; 0
   uint32_t xmf_tell(const xmf_t *x);
   void    xmf_close(xmf_t *x);
   ```
   Errors as `<mod.h>`: EINVAL not an XM libxm accepts (prescan fails),
   EFBIG, ENOMEM, open/read's own. No EBUSY: several XMs per process.
3. Length: at open, `xm_set_max_loop_count(ctx, 1)`, rate set low
   (`XMF_SCAN_RATE` 1000 Hz), generate into a scratch buffer until
   `xm_get_loop_count` > 0 or nothing more comes; frames =
   `samples * 44100 / 1000`; then `xm_reset_context`, rate 44100. Cap at one
   hour (EINVAL, as `<mod.h>`). Measure the open time for the smoke file and
   log it in the commit.
4. Seek: `xm_reset_context`, rate 1000, generate up to `frame * 1000 / 44100`
   scan frames, rate back to 44100, `pos = frame`. Precise to ~1 ms of scan
   time; check by ear in 16.39d that notes after a seek sound right (provisional,
   OPEN_QUESTIONS).
5. Read: generate float into a 256-frame scratch, convert with a clamp to
   int16 (`v * 32767`, rounded); stop at the loop point (`xm_get_loop_count`
   > 0 after a block: cut that block at the frame count from step 3).
6. SDK wiring: `ACE_XM` in `sdk/ace.mk` and `sdk/ace-program.cmake` (libxm's
   sources + `xmfile.c`, `-I sdk/xm -I sdk/xm/compat`, the force-include for
   libxm's files only); host test target in `test/host.mk` (as `test_mod`,
   lines 613-615; host builds use the real libm, compat math off).
7. Host tests `sdk/xm/test/test_xmfile.c` with fixtures from
   `sdk/xm/test/make_xm.py` (like `sdk/mod/test/make_mod.py`): a one-pattern
   tone (exact frames = rows × tick length; nonzero output; title), a song
   with a pattern jump back (length stops at the loop), sniff yes/no (MOD,
   WAV, garbage, short), truncated file (EINVAL, no crash), seek to the middle
   then read equals reading from 0 and skipping (within the 1 ms scan step:
   compare block energy, not bytes), seek past the end (clamped, read 0),
   two contexts open at once.
8. Docs: `doc/developer/xm.md` (like `mod.md`), `doc/developer/libs.md` and
   `doc/README.md` list it; `doc/developer/formats.md` if it lists formats.
   Code map in `modules/apps/player.md`.

## 16.39d: XM in `<audiofile.h>` and the programs (S)

1. `AF_XM` in `af_type_t`; `af_info_t.mod_channels` is renamed in its comment
   only to "tracker channels" and holds an XM's channel count too (no field
   rename: decision entry). Sniff order: WAV, MP3, XM, MOD (XM's signature is
   at offset 0 and exact). Dispatch in `af_read/seek/tell/close`.
2. `play`: info line `song.xm: XM, 8 channels, 3:12` (`play_core.c:17`, host
   `test_play`). `player`: format line `44.1kHz XM 8ch`, title from the
   module name, folder playlist and file dialog filter take `.xm`/`.XM`
   (`player.c:271, 291, 388, 483`). Files opens `.xm` with the player
   (`files_open.c:45`, `test_files.c`).
3. Game music: `af_open` gives XM for free; the MOD-only EBUSY retry
   (`game_music.c:287-330`) is not needed for XM. Add one host case if
   `test_game_audio` covers file kinds.
4. `test/board/audio.t`: `play -q` of a small generated XM in ROM
   (`programs/tests/`, like `tone.mod`) exits 0 and prints the info line.
5. Docs: `doc/user/apps/shell/play.md`, `doc/user/apps/gui/player.md`,
   `doc/user/apps/gui/files.md` (if it lists types), `doc/developer/audiofile.md`,
   `doc/game/audio.md` (music formats).
6. By hand (COVERAGE "Checks by hand"): Andre plays a real XM in `player`,
   seeks, listens.

## Open (OPEN_QUESTIONS "XM (16.39)")

- Float math mapped to double calls in a compat header instead of exporting
  float functions in the ABI.
- Seek and length by a low-rate scan; accuracy checked by ear.
- CPU cost with interpolation and ramping on: if the smoke shows it heavy,
  turn ramping off first.
