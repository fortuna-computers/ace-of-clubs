# Plan: `<audiofile.h>`, MP3 in `play` and `player` (11.11c)

One DEVELOP session, one commit. Needs 11.11b (`sdk/mp3/mp3.h`) and all of
11.10 (`sdk/wav/`, `programs/sh/play/`, `programs/wm/player/`). If any is
missing, stop.

## Goal

One reader interface over WAV and MP3, and the two front ends switched to
it: the same GUI as 11.10, with MP3 added.

## Decisions

- `.claude/modules/apps/player.md`: "MP3 playback (11.11)" (sniffing,
  playlist, why a separate layer) and "WAV playback (11.10)".
- What the code needs beyond the entries, `sdk/audiofile/audiofile.h`:
  ```c
  typedef struct af af_t;
  typedef enum { AF_WAV, AF_MP3 } af_type_t;
  typedef struct {
      af_type_t type;
      uint32_t  rate;
      int       channels;     // 1 or 2 (what af_read gives)
      uint32_t  frames;       // MP3: may be an estimate (exact false)
      bool      exact;        // WAV: always true
      int       src_bits;     // WAV only (0 for MP3)
      bool      src_float;    // WAV only
      int       src_channels; // WAV: the file's; MP3: = channels
      int       kbps;         // MP3 only (0 for WAV)
  } af_info_t;
  // By the first bytes: "RIFF"...."WAVE" → WAV; "ID3" or an MPEG frame
  // sync (0xFF, then (b & 0xE0) == 0xE0) → MP3; else EINVAL. The
  // extension is ignored. Otherwise the readers' errors.
  af_t *af_open(const char *path, af_info_t *info);
  af_t *af_open_mem(const void *buf, size_t len, af_info_t *info);
  long af_read(af_t *a, int16_t *out, size_t nframes);
  int af_seek(af_t *a, uint32_t frame);
  uint32_t af_tell(const af_t *a);
  void af_close(af_t *a);
  ```
  `af_t` holds the type and a `wav_t *` or `mp3_t *`; each call is a
  two-case switch (no function-pointer table: two formats). `af_open`
  reads 12 bytes to sniff, closes, and calls `wav_open`/`mp3_open` (the
  readers keep their own fds).
- Build: `ACE_AUDIOFILE := $(ACE_SDK)/audiofile/audiofile.c $(ACE_WAV)
  $(ACE_MP3)` in `sdk/ace.mk`, the same in `sdk/ace-program.cmake`;
  include dir; header list; `sdk/README.md`.
- `play`: `wav_*` → `af_*`; `play_fmt_info` takes `const af_info_t *`:
  WAV as before, MP3 `44100 Hz, MP3 128 kbps, stereo, 3:25` (`mono`/
  `stereo`; `~3:25` when not `exact`). Error text "not a WAV file" →
  "not an audio file". Stack 32 KB (`program_stack_size_play` in
  `kernel/main/rom.cmake:31`; or 11.11a's measured number plus margin).
- `player`: `wav_*` → `af_*`; format line `44kHz 128kbps stereo` for MP3;
  message "NOT A WAV" → "NOT AUDIO"; title strips `.wav` and `.mp3`
  (case-insensitive); `pl_playlist` keeps `.wav` and `.mp3` (case-
  insensitive), sorted together; file dialog filter
  `"Audio files|*.wav;*.WAV;*.mp3;*.MP3|All files|*"`; stack 32 KB (the
  decode runs in the `ui_watch_fd` callback on the main thread). Start
  menu unchanged.
- Files: `.mp3` → `FO_PLAYER` in `programs/wm/files/files_open.c` next to
  `.wav`.

## Steps

1. `sdk/audiofile/audiofile.[ch]` (~120 lines), build glue.
2. Host tests `sdk/audiofile/test/test_audiofile.c` in `test/host.mk`.
3. `play`: switch to `af_*`, `play_fmt_info`, error text, stack; update
   `programs/sh/play/test/test_play.c` (info line: an MP3 case, the
   estimated `~`). Link `ACE_AUDIOFILE` instead of `ACE_WAV`.
4. `player`: switch to `af_*`, format/message/title/playlist/filter;
   update `programs/wm/player/test/test_player.c` (playlist with
   `.mp3`/`.MP3` mixed with `.wav`, order; title strip). Link
   `ACE_AUDIOFILE`.
5. Files: `.mp3` case and a test in `programs/wm/files/test/test_files.c`.
6. Board test `test/board/audio.t`: `play -q <tests>/tone.mp3; echo $?` →
   `0` (the fixture from 11.11a); the existing `hello.txt` case's
   expected text → `not an audio file`.
7. Docs: `doc/developer/audiofile.md` (API, sniffing, `exact`), linked
   from `doc/developer/README.md` and `doc/README.md`'s tree; `wav.md` and
   `mp3.md` point to it as the usual entry. `doc/user/apps/shell/play.md`
   and `doc/user/apps/gui/player.md`: MP3, the `~` length, the messages.
   `.claude/modules/apps/player.md` Code map: `sdk/audiofile/`.
   `.claude/COVERAGE.md`: `audio.t`'s line; "Checks by hand": an MP3
   from the SD plays in `player` (seek, length, next across a `.wav`).
8. `make test`, build, run the full battery. Commit ("Audio: 11.11c
   audiofile.h, MP3 in play and player"), delete this plan, mark 11.11c
   and 11.11 done, move 11.11 to Part 2 of `TASKS.md`. Push.

## Tests (host, `test_audiofile.c`)

- Sniff: a WAV in memory → `AF_WAV`, `exact`, `kbps` 0, info equal to
  `wav_open_mem`'s; `sdk/mp3/test/cbr_info.mp3` and `id3.mp3` → `AF_MP3`
  (reuse 11.11b's fixtures), info equal to `mp3_open_mem`'s; a `.mp3`
  named file holding a WAV opens as WAV (extension ignored).
- Text, 4 bytes, empty → `EINVAL`; `RIFF` without `WAVE` → `EINVAL` (from
  the WAV reader); missing file → `ENOENT`.
- `af_read`/`af_seek`/`af_tell` pass through for both types (seek middle,
  read, tell).
- `af_close(NULL)` is fine.

## Open

Nothing new.
