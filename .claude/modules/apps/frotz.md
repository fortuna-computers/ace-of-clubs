# Z-machine interpreter (`frotz`, `dfrotz`)

Task 14.28. Text adventures (Z-code story files, versions 1-5, 7, 8) on the vendored Frotz
core: the window program `/sys/wm/frotz` with our own Z-machine screen widget, and
upstream's text front end `/sys/sh/dfrotz`. Story files ship in `/sys/zcode/`.
Behavior: `doc/user/apps/gui/frotz.md` and `doc/user/apps/shell/dfrotz.md` (written by
14.28b-e).

## Code map

Created by 14.28b; c-f add their files.

- `programs/lib/frotz/` (14.28b): the Frotz 2.55 core, vendored (`README.ace`: version, URL, every `ACE PATCH`; none yet). `common/` and `blorb/` are upstream's `src/common` and `src/blorb`; `common/defs.h` and `common/hash.h` are ours (upstream's Makefile generates them); `dumb-params.txt`, `COPYING`.
- `programs/sh/dfrotz/` (14.28b): upstream's `src/dumb/` unchanged (`/sys/sh/dfrotz`). `rom.cmake`: `program_sources_dfrotz` lists the core's `.c` files, `program_cflags_dfrotz` has `-I` on `blorb/` (so the dumb files' `"../common/frotz.h"` resolves), `-w`, `-std=gnu11` (frotz.h typedefs `bool`), `-include string.h -include stdlib.h` (missing.c lacks them).
- `test/board/dfrotz.t` (14.28b); `programs/tests/czech.z5` is its fixture (czech.z5 moved there from `test/board/zcode/`).

- `programs/wm/frotz/` (14.28c): `zscreen_text.[ch]` the model with no ui calls (`zt_*`: paragraphs with a pen per run, wrap at spaces, history cap in wrapped lines, clear mark, input tail and caret; `zg_*`: the upper window's grid), `zscreen.[ch]` the widget (`zs_*`, `refresh_rows` repaints only rows whose `zt_line_sig` changed; selection `zt_sel_*`, `zs_copy`), `frotz.c` the demo window (14.28d replaces its `main`), `test/test_zscreen_text.c` (host, `test/host.mk`), `test/board/frotz.t`. `rom.cmake`: `program_uses_frotz ui`.
- `programs/wm/frotz/` (14.28d): `frotz.c` main (checks the story, opens the window, calls the core's renamed `main`, `-Dmain=frotz_core_main` in `rom.cmake`), `zui.[ch]` the window side (ui.h; window, menus, key queue, loop `zui_wait`, dialogs), `zos.h` + `zos_screen.c` (output `os_*`: lower window as a text stream, upper window as the grid, header), `zos_input.c` (`os_read_line`/`os_read_key`, timed input, `os_tick` pump), `zos_misc.c` (story, names, save dialog, fatal, quit), `zmap.[ch]` (keys, colors, input line, save paths; host-tested by `test/test_zmap.c`). ui.h and frotz.h cannot meet (both define `bool`): `zui.h` is the wall. The core patch is `common/screen.c`'s two weak hooks (`programs/lib/frotz/README.ace`).
- `programs/wm/frotz/` (14.28e): `zcode_index.[ch]` (the `zcode.txt` parser and `zi_is_story`), `zpick.[ch]` (reads a folder and its index, sorted titles), `zui_pick_list` in `zui.c` (the list over the window, Esc through a 1x1 cancel button), `test/test_zcode_index.c` (host). `programs/zcode/zcode.txt` is the shipped index; `OPEN_FROTZ` in `sdk/util/open_util.c`; `[Emulators] Frotz` in `programs/etc/start.menu`.
- `programs/zcode/` (14.28a): the story files shipped as `/sys/zcode/` and `SOURCES.md` (per story: license, source, serial). `czech.z5` (now `programs/tests/`): the Z-machine compliance test (Amir Karger, 2003, free license in its README), for `dfrotz.t`.

## Decisions

- **2026-12-19, Frotz (14.28).** Andre's choices:
  - **Window program, own screen widget.** `frotz` is a `/sys/wm` program whose screen is
    a widget written for it (`programs/wm/frotz/zscreen.c`), not `ui_term` fed with ANSI.
    Why: libvterm keeps scrollback only when the scroll region starts at row 0
    (`sdk/vterm/src/screen.c:221-222`), and nearly every game keeps a status line or
    upper window at the top, so story text would be lost; the widget also maps Frotz's
    windows, styles and colors directly, keeps only the lower window's text as history,
    and rewraps it on resize. The widget stays in the program (one user); it moves to
    `sdk/ui` only when a second one appears. Rejected: a text program in `term` (cheaper,
    same scrollback problem).
  - **Core: Frotz** (GPL-2.0-or-later, compatible with the project's AGPLv3), latest
    release, `src/common/` and `src/blorb/` vendored unchanged into `programs/lib/frotz/`
    (`ACE PATCH` marks any change), compiled into each program through
    `program_sources_*`. Rejected: Bocfel (needs a Glk layer first), our own interpreter.
  - **`dfrotz` too.** Upstream's dumb front end (`src/dumb/`) built as `/sys/sh/dfrotz`:
    plays on the UART and over ssh, and is what the board tests drive (they cannot drive
    a window). Whether the two programs share the core as a 16.58 shared library is
    decided by 14.28b's size measurement.
  - **Stories in the ROM.** About five freely distributable games in `/sys/zcode/`
    (`programs/zcode/`), with an index `zcode.txt` for titles; collected first (14.28a),
    then Andre's OK on sizes and licenses. `COMPRESS` (16.61) if done by then.
  - **Defaults Andre accepted:** title "Frotz - <story>"; no story → a picker of
    `/sys/zcode/`; File > Open Story... (file dialog, `*.z1`-`*.z8`, `*.zblorb`), Files and
    Start menu `[Emulators]` > Frotz open it; saves in Quetzal (`.qzl`) through the file
    dialog, default `$HOME/zsaves/<story>.qzl` (folder created on first use), transcripts
    there as `.txt`; font 0 by default, View > Font..., saved as `[frotz] font`; default
    colors from the theme, a game's colors mapped to the nearest card palette entry;
    bold by overstrike and italic by a shifted top half (as `ui_view`), reverse swaps,
    fixed-pitch looks the same (all fonts are monospace); lower-window history of the last
    2000 wrapped lines, rewrapped on resize or font change, scrollbar/wheel/PgUp/PgDn,
    snaps to the bottom on input, no `[MORE]`; upper window a non-scrolling grid, the v3
    status line a bar; input line with Left/Right/Home/End/Backspace/Delete and 20
    commands of Up/Down history; timed input and single-key reads; sound effects 1 and 2
    → `ace_beep`, Blorb samples ignored; the core runs on the main thread and its
    `os_read_*` pump the widget library (`ui_fd`, `ui_next_timeout`, `ui_dispatch`); closing
    the window asks "Quit? Unsaved progress is lost."; v6 stories refused with an error
    box; undo is Frotz's own (the game's `undo` command), no menu item; selection and
    copy come last (14.28f).
  - **Core as a copy in each program (14.28b).** `dfrotz` stripped is 82 KB in all, so the
    core is under 80 KB: no shared library. `frotz` compiles the same `program_sources`.
    The dumb front end needs only `atof`, added to `sdk/symbols.txt`; `basename` and
    `strndup` come from the core's own `missing.c` (`NO_BASENAME`, `NO_STRNDUP` in
    `defs.h`). `dfrotz` runs on the default 8 KB stack (4.2 KB used).
  - **Approved in advance (2026-12-19).** Andre's OK on 14.28a's stories and 14.28b's smoke
    is given ahead: sessions report in `QUEUE_REPORT.md` (or the conversation) and go on.
    Ship only stories whose terms allow redistribution. The core is a private shared
    library if its share is over ~80 KB, else a copy in each program. Missing libc pieces
    (sscanf, strtok, atof, getopt) may be added to the SDK (`sdk/symbols.txt`), listed in
    the report.
- **2026-12-21, Theme dialog reboot (18.9.3).** (Andre.) Reproduce on the board and read the panic before fixing. Lead: frotz runs on the default 8 KB stack and opens the theme dialog (a `ui_view` preview) from deep inside the Z-machine's input wait; a stack overflow halts the chip (`doc/internals/memory.md`). Fix by the measured peak (`program_stack_size_frotz`), and check notepad and term the same way. A kernel side that lets a program reboot the computer (beyond the documented overflow halt) is fixed here if small, else becomes a task. Plan: `frotz-theme-reboot.md`. **Done:** confirmed a stack overflow in task frotz (panic log, 2026-12-21); measured peaks with 64 KB stacks: frotz 9.8 KB, notepad 4.8 KB, term 5.8 KB (71% of 8 KB, left at the default); frotz now 16 KB (`rom.cmake`). The kernel still halts the chip on any overflow (documented), so no kernel change.

## Open

OPEN_QUESTIONS "Frotz (14.28)".
