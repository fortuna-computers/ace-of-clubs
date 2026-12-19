# 16.58e Shared libraries: libaudio and libgame

## Goal
`/sys/lib/libaudio.so.1` and `/sys/lib/libgame.so.1`; every `/sys` program that compiled in the
audio file readers or the game library links them instead. Saves ~0.85 MB of `/sys`: each game
carries ~69 KB of audiofile and ~23 KB of game library of its ~120 KB (measured 2026-12-19 by
symbol attribution; libaudio alone links to ~60 KB, libgame ~39 KB). Needs 16.58b (SDK) and
16.58c (`libwm`); not 16.58d.

## Decisions
`.claude/modules/kernel/loader.md`, decision "Shared libraries (16.58)" (its 16.58e line). Contents:
- `libaudio.so.1`: `ACE_AUDIOFILE` (`sdk/audiofile/audiofile.c` + `ACE_WAV`, `ACE_MP3`,
  `ACE_MOD`, `ACE_XM`). No NEEDS.
- `libgame.so.1`: `sdk/game/game_*.c` only (no wm client, no audio); NEEDS `audio wm`.
- Switch: `play` (`USES audio`), `player` (`USES ui audio`; `play_core.c` stays in its sources),
  `snake`, `drop`, `lander`, `swarm`, `solitaire`, `gamedemo`, `gametest` and the Lua `game.so`
  (`USES game`; `GAMES_COMMON` stays in the games' sources). Lines today:
  `kernel/main/rom.cmake:91` (play), `:112` (player), `:138` (game.so), `:144-156` (games, demo, test);
  re-read them as 16.58c left them.
- Stay static: `xmsmoke` (`ACE_XM`, `rom.cmake:45`) and `mp3smoke` (they go into `tests.tgz`, 16.59).
- Static recipes keep working for outside projects: `SOURCES ${ACE_GAME}` / `${ACE_AUDIOFILE}`
  still link private copies. If 16.58c split `ACE_GAME` into a wm-less variant, follow its
  naming for the audio-less one (game sources alone); otherwise add one the same way.
- Public variables: only internal ones exist (`XM_PRESCAN_DATA_SIZE`, `sdk/xm/src/load.c:112`, used
  by `sdk/xm/xmfile.c:60`; `gb_window`/`gb_card`, `sdk/game/game_backend.h:31-32`), each used only
  inside its own library, so the functions-only check should pass. If it reports a program using
  a variable, give it a getter function and document it on the header's `doc/` page.

## Steps
1. Record flash before: `rom.bin`'s size (`kernel/build/esp32s3/rom.bin`) and the sizes of
   `/sys/games/*`, `play`, `player`, `game.so` from `rom.manifest`.
2. `sdk/ace-program.cmake` and `sdk/ace.mk`: add `audio` and `game` to `ACE_SDK_LIBRARIES` the way
   16.58c/d added theirs (`game` NEEDS `audio wm`). `make test-sdk` still passes.
3. `kernel/main/rom.cmake`: build both into `/sys/lib` as 16.58c/d did; switch the programs above
   to `program_uses_*`, removing `${ACE_GAME}` / `${ACE_AUDIOFILE}` from their sources.
   `readelf -d` each: `NEEDED libgame.so.1` (games, game.so) or `libaudio.so.1` (play, player).
4. Fix whatever the functions-only check reports (see Decisions).
5. If `programs/chip8/` exists by then (14.27c), switch it to `USES game` too.
6. Measure after; before/after in the commit message (flash of `/sys`, a game's size, `ps`
   image size of a running `snake`).
7. Docs: `doc/developer/shared-libraries.md` (list libaudio and libgame); `doc/game/README.md` and
   `doc/game/game-h.md` (build: `USES game` / `ACE_USES = game`); `doc/developer/audiofile.md`
   (`USES audio`); `wav.md`, `mp3.md`, `mod.md`, `xm.md` (one line each: inside libaudio for
   `/sys`; the single-format recipes stay static).

## Tests
- Host: `make test` and `make test-sdk` (static paths unaffected).
- Full board battery (`/test`): `games.t`, `game.t`, `gamelua.t`, `audio.t` exercise the switched
  programs; a missing symbol shows on the debug console when a program fails to start.
- Hand check (COVERAGE "Checks by hand"): a game's music and sound effects still play (Drop's
  Korobeiniki); `player` plays an MP3 and a MOD.

## Open
- Nothing known. If libgame's audio backend (`game_audio_ace.c`) turns out to need a variable
  from the program, stop and ask.
