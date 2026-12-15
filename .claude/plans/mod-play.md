# Plan: MOD in `<audiofile.h>`, `play`, `player`, Files and games (11.12b)

One DEVELOP session, one commit. Needs 11.12a (`sdk/mod/`) and 11.11c
(`sdk/audiofile/`, MP3 in `play` and `player`). If either is missing,
stop.

## Goal

`AF_MOD` in `<audiofile.h>`, so `play`, `player` and the game library's
music and sounds take `.mod` files with no format code of their own.

## Decisions

- `.claude/modules/apps/player.md`: "MOD playback (11.12)" (sniff order,
  front ends, games) and "MP3 playback (11.11)" (`<audiofile.h>`).
- `sdk/audiofile/audiofile.h`: `AF_MOD` added to `af_type_t`;
  `af_info_t` gains `int mod_channels;` (MOD: the module's, 1..32; else
  0). For MOD: `rate` 44100, `channels` 2, `exact` true, `src_*` and
  `kbps` 0. `af_t` holds a `mod_t *` as the third case of each switch.
- `af_open`: read up to 1084 bytes (was 12). Order: `RIFF`...`WAVE` →
  WAV; at least 1084 bytes and a signature micromod knows at offset 1080
  (call `micromod_calculate_mod_file_len`, or a small `mod_sniff(const
  void *hdr, size_t len)` in `<mod.h>` if that reads cleaner; DEVELOP's
  pick) → MOD; `ID3` or MPEG sync → MP3; else `EINVAL`. `af_open_mem`
  the same on the buffer. A second MOD while one is open → the reader's
  `EBUSY`.
- Build: `ACE_AUDIOFILE` adds `$(ACE_MOD)` (`sdk/ace.mk`,
  `sdk/ace-program.cmake`).
- `play`: info line `MOD, 4 channels, 2:31` (`1 channel` singular).
- `player`: format line `44kHz MOD 4ch`; title strips `.mod` too
  (case-insensitive); `pl_playlist` keeps `.mod`; file dialog filter
  `"Audio files|*.wav;*.WAV;*.mp3;*.MP3;*.mod;*.MOD|All files|*"`.
- Files: `.mod` → `FO_PLAYER` in `programs/wm/files/files_open.c`.
- Games: `game_music_file` and `game_sound_load` go through `<audiofile.h>`
  (9.17h3/h4), so MOD works there unchanged, with one catch: one MOD per
  process. If 9.17h4 is built, make `game_music_file` close the current
  music file before `af_open` of the new one (today it may open first),
  so MOD → MOD music changes work; `game_sound_load` of a MOD while MOD
  music plays returns -1 with `EBUSY` (documented). If 9.17h3/h4 are not
  built yet, skip the game steps and add a line to their plans instead.

## Steps

1. `sdk/audiofile/`: `AF_MOD`, sniffing, the switches.
2. Host tests in `sdk/audiofile/test/test_audiofile.c`.
3. `play`: info line; test in `programs/sh/play/test/test_play.c`.
4. `player`: format line, title, playlist, filter; tests in
   `programs/wm/player/test/test_player.c`.
5. Files: `.mod` case and a test in `programs/wm/files/test/test_files.c`.
6. Games (see Decisions): the close-before-open change in `game_music.c`
   with a host test (MOD music replaced by another MOD → both open
   without `EBUSY`); `gametest` sound mode: `game_music_file` of
   `tone.mod` → 0, `playing` true, then false after its length + 200 ms.
7. Board test `test/board/audio.t`: `play -q <tests>/tone.mod; echo $?`
   → `0`.
8. Docs: `doc/developer/audiofile.md` (MOD type, `mod_channels`, the sniff
   order, one MOD per process); `doc/user/apps/shell/play.md` and
   `doc/user/apps/gui/player.md` (MOD, the lines shown);
   `doc/game/audio.md` "Music files" (MOD, and the one-MOD-per-process
   catch for `game_sound_load`); `.claude/modules/apps/game.md` "Kinds":
   "WAV or MP3" → "WAV, MP3 or MOD". `.claude/COVERAGE.md`: `audio.t`'s
   line; "Checks by hand": a real MOD from the SD plays in `player`
   (sounds right, seek, length, next across an `.mp3`), and as game music.
9. `make test`, build, run the full battery. Commit ("Audio: 11.12b MOD
   in audiofile, play, player, Files and games"), delete this plan, mark
   11.12b and 11.12 done, move 11.12 to Part 2 of `TASKS.md`. Push.

## Tests (host, `test_audiofile.c`)

- `sdk/mod/test/tone.mod` → `AF_MOD`, rate 44100, channels 2, `exact`,
  `mod_channels` 4, frames equal `mod_open`'s; `six.mod` → 6.
- A MOD file named `.wav` opens as MOD (extension ignored).
- A 1083-byte file with a MOD-like start → `EINVAL`; a WAV and an MP3
  still sniff as before (the 11.11c cases pass unchanged).
- Read/seek/tell pass through for MOD.
- Two `af_open` of MODs → the second `EBUSY`; after `af_close`, fine.

## Open

Nothing new.
