# 16.58c Shared libraries: libwm and libui

## Goal
`/sys/lib/libwm.so.1` and `/sys/lib/libui.so.1`; every `/sys` program that compiled in the WM
client or the widget library links them instead. Needs 16.58a and 16.58b.

## Decisions
`.claude/modules/kernel/loader.md`, decision "Shared libraries (16.58)". Contents:
- `libwm.so.1`: `ACE_WM_CLIENT` (`sdk/wm/wm_client.c`, `wm_proto.c`, `fortuna_client.c`).
- `libui.so.1`: `sdk/ui/ui_*.c`, NEEDS wm.
- `ACE_UI_VIEW`, `ACE_UI_CODE`, `ACE_UI_TERM`, `ACE_UI_BM`, `ACE_GAME` stop carrying
  `${ACE_UI}`/`${ACE_WM_CLIENT}` for programs that `USES ui`/`USES wm` (keep a static variant
  for outside projects that use `SOURCES ${ACE_UI_VIEW}`: e.g. `ACE_UI_VIEW_ONLY` without ui,
  and `ACE_UI_VIEW` = that + `${ACE_UI}`; name them as fits `ace-program.cmake`).
- Programs that draw on the card directly without the WM (`ACE_FORTUNA_CLIENT` alone) stay as
  they are.

## Steps
1. Before anything: record the flash use (`du`-style sum of the ROM manifest, or `rom.bin`'s size
   and the `rom` partition's 12.52 MB) and the sizes of `/sys/wm/*`, for the commit message.
2. `rom.cmake`: build the two libraries into `/sys/lib`; switch `program_sources_*` lines
   (`kernel/main/rom.cmake:90-165`: wm, wmtest, wmdemo, screenshot, wificonf, settings, calc,
   player, synth, notepad, hexedit, i2cgui, files, mdview, help, gopherwin, ftpwin, ide, pixed,
   imgview, term, uitest, uidemo, the games, gamedemo, gametest, and the Lua modules `ui.so`,
   `game.so`) to `USES ui` / `USES wm`. Grep `rom.cmake` for `ACE_UI` and `ACE_WM_CLIENT`
   for the full list. Check with `readelf -d` that each has its `DT_NEEDED`.
3. Fix whatever the functions-only check finds (a public variable becomes a function; none was
   found in `sdk/ui` or `sdk/wm` headers on 2026-12-19, only `ui_internal.h`'s `ui_g`, which
   stays inside the library).
4. `uidemo` calls `ui__view_*`: fine while the library exports everything.
5. Measure again; write the before/after (flash of `/sys`, a few program sizes, PSRAM of one
   running `calc` in `ps`, start time of `files` if it changed noticeably) in the commit message
   and in `doc/internals/memory.md` if that page lists ROM disk use.
6. Docs: `doc/developer/shared-libraries.md` lists libwm and libui; `doc/developer/gui/` pages
   that say "add `ACE_UI` to SOURCES" switch to `USES ui`; `sdk/example` if it is a window
   program.

## Tests
- Full board battery (`/test`): every window program and game is exercised there (`wm.t`,
  `calc.t`, `files.t`, `ide.t`, `games.t`, `uilua`, ...). Nothing new to write beyond
  16.58a's; if a program fails to start, the debug console names the missing symbol.
- Hand check (COVERAGE "Checks by hand"): open five window programs at once and compare `ps`
  PSRAM with before.
