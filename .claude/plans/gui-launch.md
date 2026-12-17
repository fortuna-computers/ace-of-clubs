# Plan: window programs open without a terminal (9.22)

## Goal
File Manager runs every executable in `/sys/wm/term` today
(`programs/wm/files/files_open.c:40`), so a window program (Notepad, a
game, your own `sdk/ui` program) opens with a terminal next to it. After
this task, window programs run directly and text programs still run in
`term`.

## Decisions
See `modules/apps/files.md` DECISIONS "Window programs open without a
terminal (9.22)". What the code needs beyond it:

- **The mark.** In `sdk/wm/wm_client.h`:
  ```c
  // Marks the program as a window program: File Manager then runs it without
  // a terminal. sdk/ui and sdk/game use it; a program on the raw client
  // writes it once at file scope.
  #define WM_GUI_PROGRAM() \
      __attribute__((used, retain, section(".ace.gui"))) \
      static const unsigned char wm_gui_mark_ = 1
  ```
  (The exact form is DEVELOP's call; the section name `.ace.gui` and the
  macro name are fixed.) Use it in `sdk/ui/ui_loop.c` (where `ui_init`
  lives), `sdk/game/game_backend_wm.c`, `programs/tests/wmdemo/wmdemo.c` and
  `programs/tests/wmtest/wmtest.c`. Not in `sdk/wm/wm_client.c`:
  `screenshot` and `wm` link it (`kernel/main/rom.cmake:82-85`) and are text
  programs. Programs link with `-Wl,--gc-sections`
  (`sdk/ace-program.cmake:137`, `sdk/ace.mk:42`): `retain` (GCC ≥ 11; the
  toolchain is esp-15.2.0) is what keeps the section.
- **Detection**, a new plain-C file in File Manager:
  `programs/wm/files/files_gui.c` / `.h`:
  `bool fg_is_gui(const char *path, const unsigned char *head, size_t n);`
  `head`/`n` are the first bytes File Manager already reads
  (`files.c:235-245`, up to 512).
  1. `head` starts with `\x7fELF`: open `path` and read the ELF32 header,
     then the section headers (`e_shoff`, `e_shnum`, `e_shentsize`) and the
     section-name string table (`e_shstrndx`) with `pread`. True if a
     section is named exactly `.ace.gui`. Use its own minimal ELF32 structs
     (little endian; check `EI_CLASS` = 32-bit and that `e_shentsize` and
     the offsets are inside the file). Any read or format error gives false.
  2. `head` starts with `#!`: take the interpreter path (up to the first
     space, tab or newline). True if that file is an ELF with the mark
     (step 1 on it; read its own head). One level only: an interpreter that
     is a script gives false here.
  3. Otherwise, or after step 2 gave false: true if some line in `head`
     trimmed of spaces and tabs (and a trailing `\r`) is exactly
     `-- ace: gui` or `# ace: gui`.
  4. Otherwise false.
- **Opener.** `files_open.h:8`: add `FO_SELF`. `fo_open_with` gets one more
  argument, `bool gui`: `exec && gui` → `FO_SELF`,
  `exec` → `FO_TERM`, the rest unchanged. `fo_opener_path(FO_SELF)` returns
  NULL. `open_file` (`files.c:233`) calls `fg_is_gui` only when `exec`; for
  `FO_SELF` it spawns `path` with `argv = { path, NULL }` (same spawn
  attributes as today); otherwise it spawns as today. The error box for a
  failed spawn names `path` in both cases.

## Steps
1. **Smoke test** (then go on, unless it fails): add the macro and use it in
   `ui_loop.c` only; build; `readelf -S` on `notepad` (in the build tree's
   ROM staging) shows `.ace.gui`; flash and open Notepad from the Start menu
   to confirm the kernel's ELF loader accepts the extra section. If the
   section is missing or the loader refuses it, stop and report to Andre.
2. Add the macro to `game_backend_wm.c`, `wmdemo.c`, `wmtest.c`.
3. `files_gui.c/.h` and its host tests; add both to `test_files` in
   `test/host.mk:245`.
4. `FO_SELF` in `files_open.[ch]`, `open_file` in `files.c`; update the
   existing `fo_open_with` tests for the new argument.
5. Run `readelf -S` over every ELF of the ROM's `wm`, `games` and `sh`
   folders and list which carry `.ace.gui` in the commit message. Expected:
   all of `/sys/wm` except `wm` (and `term`, which uses sdk/ui and so is
   marked, which is right), all of `/sys/games`, none of `/sys/sh`.
6. Docs (same commit):
   - `doc/user/apps/gui/files.md`, "Opening" (line ~36): the new rules.
   - `doc/developer/gui/wm-client.md`: `WM_GUI_PROGRAM()`: what it does and
     that `sdk/ui` and game programs need not write it.
   - `doc/developer/gui/ui.md` and `doc/developer/gui/gui-overview.md`:
     one line each, if they talk about launching.
   - `doc/developer/lua/lua-ui.md`: scripts add `-- ace: gui` so File
     Manager opens them without a terminal.
   - `.claude/modules/apps/files.md` Code map: `files_gui.c`.
   - `.claude/COVERAGE.md`: the new host tests; "Checks by hand": double-click
     Notepad, a game and a Lua `ui` script with the marker in File Manager:
     no terminal; a text program (`/sys/sh/ls`) still opens in `term`.
7. `TASKS.md`: move 9.22 to Part 2; delete this plan in the same commit.

## Tests (host, `programs/wm/files/test/test_files.c`)
Build small ELF32 files in a temporary folder from the test (a header, a
section header table, a `.shstrtab`), and scripts:
- ELF with `.ace.gui` → true; ELF with other sections only → false;
  a section named `.ace.guix` or `.ace.gu` → false.
- ELF truncated before the section headers, `e_shstrndx` out of range,
  a name offset past the string table, 64-bit class → false, no crash.
- Not an ELF, not a script (binary data) → false.
- `#!` to a marked ELF → true; to an unmarked ELF → false; to a missing
  file → false; to a script that has the marker → false (one level).
- `#!/sys/sh/lua` (missing on the host) with `-- ace: gui` on line 3 → true;
  `  -- ace: gui  ` → true; `-- ace: gui, please` → false; `# ace: gui` →
  true; the marker only after byte 512 (`n` = 512) → false; CRLF lines →
  true.
- `fo_open_with`: exec and gui → `FO_SELF`; exec, not gui → `FO_TERM`;
  not exec with gui true → by extension as before.

`make test` passes; the board battery is not affected (File Manager's open
is not driven there; grep `test/board/` for `files` to confirm).

## Open
- Nothing.
