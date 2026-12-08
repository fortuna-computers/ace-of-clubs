# Plan: 15.1 + 15.2 libvterm in the SDK, and the test program that proves it

## Goal
Vendor libvterm (Paul Evans, MIT) unchanged into the SDK as a library compiled
into each program that uses it, like `sdk/ui` and `sdk/fortuna_client`, and prove
it works on the host (`make test`) and on the board (`/sys/tests/vtdump` + a
battery file). It is the escape-sequence parser and screen model for the GUI
terminal (9.3) and the SSH client (8.12). Nothing in this task draws on screen.

Order agreed for 9.3 (Andre, 2026-12-08): this plan (15.1/15.2), then 15.3
(pseudo-terminals in the kernel, its own plan), then 9.3 (the window program).

## Decisions (Andre, 2026-12-08)
1. **Where**: `sdk/vterm/`, upstream files copied unchanged, compiled into each
   program that lists `ACE_VTERM` (as `ACE_UI`). Not a kernel ABI, not a `.so`.
2. **Version**: the latest release tarball, 0.3.3 (2023) when planned. Check
   https://www.leonerd.org.uk/code/libvterm/ for a newer *release* first; take
   a release, never a bzr/git snapshot. The tarball carries the generated
   `src/encoding/*.inc` and `src/fullwidth.inc`, so the build needs no Perl.
3. **Tests**: our own C host tests in `make test`, plus a board program
   `vtdump` and a battery file `vterm.t`. Upstream's Perl test suite (`t/`) is
   not wired into the build (it would add Perl, and the code is unchanged);
   running it once by hand while vendoring is welcome, not required.
4. **No Lua binding** for now (only C users are planned).

## Steps

1. **Fetch and vendor.** Download `libvterm-0.3.3.tar.gz` (or the newer release)
   from https://www.leonerd.org.uk/code/libvterm/ (Launchpad mirrors it). Copy
   into `sdk/vterm/`, unchanged:
   - `LICENSE`
   - `include/vterm.h`, `include/vterm_keycodes.h`
   - `src/*.c`, `src/*.h`, `src/fullwidth.inc`, `src/encoding/*.inc`
     (`*.tbl` too, they are the sources of the `.inc`).
   Leave out the Makefile, `t/`, `bin/`, `doc/`, `find-wide-chars.pl`.
   If a needed `.inc` is missing from the tarball, stop and tell Andre (it
   would need Perl once to generate it). Add `sdk/vterm/README.ace`: the
   version, the URL, the date, "upstream files unchanged; to update, re-copy
   the same list", and the note that the library allocates with the
   program's `malloc` (PSRAM).
2. **SDK build recipes** (both must agree; `make test-sdk` checks it):
   - `sdk/ace.mk`: `-I $(ACE_SDK)/vterm/include` in `ACE_CFLAGS`;
     `ACE_VTERM := $(wildcard $(ACE_SDK)/vterm/src/*.c)` with a comment in the
     style of `ACE_UI` ("The terminal emulator library (<vterm.h>: vterm_new(),
     vterm_input_write()...)"); add its headers to the header-dependency list.
   - `sdk/ace-program.cmake`: the same (`file(GLOB ACE_VTERM ...)`, include dir).
   - Warnings: upstream code compiled with our `-Wall -Wextra` may warn. Do not
     edit upstream files; if it warns, add a per-source flag (e.g.
     `-Wno-unused-parameter`, or `-w` as done for neatvi) in both recipes and
     `rom.cmake`, with a comment.
   - `sdk/README.md`: a short "Terminal emulation" section: what libvterm is,
     `$(ACE_VTERM)` / `${ACE_VTERM}`, the memory note (step 5), pointer to
     `vterm.h` and upstream's docs.
3. **Board program `programs/tests/vtdump/vtdump.c`**, in `/sys/tests`
   (`kernel/main/rom.cmake`: `set(program_sources_vtdump ${ACE_VTERM})`, and
   the `vterm.h` headers in the dependency list next to `ui.h`).
   `vtdump [-a] ROWS COLS`:
   - Validates ROWS 1..200 and COLS 1..400 (else usage on stderr, exit 2).
   - `vterm_new`, `vterm_set_utf8(vt, 1)`, screen layer with
     `vterm_screen_reset(screen, 1)`, alternate screen enabled; NULL from
     `vterm_new` -> "vtdump: out of memory", exit 1.
   - Reads stdin in 512-byte chunks to EOF, each into `vterm_input_write`.
     Replies libvterm produces (DA, DSR) are discarded (no output callback).
   - Prints the screen: one line per row, text as UTF-8, trailing blanks
     trimmed, the second cell of a wide character skipped, empty cells as
     spaces. Then `cursor ROW,COL` (1-based, like `ESC [ row ; col H`).
   - With `-a`: after that, one line per run of cells with non-default pen,
     `attr ROW,COL-COL bold underline=N italic reverse fg=N bg=N` (only the
     attributes set; colors as palette index, or `#rrggbb` for RGB).
   - Exit 0. Frees everything (`vterm_free`).
4. **Host tests `sdk/vterm/test/test_vterm.c`** (our file, the only one we add
   under `sdk/vterm/`), in `kernel/Makefile`'s `test` target. Upstream sources
   are built there without `-Werror` (separate flags variable, e.g.
   `VTERM_HOST_CFLAGS = -std=c99 -g -w`), the test file with `HOST_CFLAGS`.
   Style as `sdk/ui/test/` (`assert`, one function per case). A helper feeds a
   string to a fresh 5x20 terminal and compares the screen rows and the
   cursor. Cases:
   - plain text; `\r\n`; wrap at the last column (autowrap: the 21st
     character lands on the next row); text past the bottom row scrolls up.
   - cursor moves: CUP `ESC[3;5H`, CUU/CUD/CUF/CUB, clamped at the edges
     (`ESC[99;99H` -> 5,20), `ESC[H` home.
   - erase: ED 0/1/2 (`ESC[J`, `ESC[1J`, `ESC[2J`), EL 0/1/2.
   - scroll region: `ESC[2;4r` then line feeds at row 4 scroll only rows 2-4.
   - insert/delete: ICH, DCH, IL, DL.
   - SGR: bold, reverse, fg 31 / bg 44, 256-color `38;5;196`, truecolor
     `38;2;1;2;3`, reset `0`: check the cell pens.
   - UTF-8: `é` (2 bytes), `€` (3 bytes), a wide CJK `中` takes 2 cells; a
     malformed byte gives U+FFFD; a UTF-8 sequence split across two
     `vterm_input_write` calls still decodes.
   - an escape sequence split across two writes (`ESC[` | `3;5H`).
   - alternate screen: `ESC[?1049h`, write, `ESC[?1049l`: the main screen is
     back unchanged.
   - replies: `ESC[6n` produces `ESC[R;CR` through `vterm_output_read`; DA
     (`ESC[c`) produces a reply starting `ESC[?`.
   - resize: `vterm_set_size` to 3x10 and back keeps the top-left text.
   - damage: with the screen callbacks set, writing one character reports a
     damage rectangle that covers it (9.3 draws from these callbacks).
   - memory: create and free a 50x160 terminal 100 times (no leak shows under
     the host's sanitizer if available; otherwise just no crash).
5. **Measure memory on the board** and write the number in `README.ace` and
   `sdk/README.md`. Add `-m` to `vtdump`: before freeing the terminal, find its
   own pid in `ace_proc_list` (`<ace/proc.h>`) and print `mem N` (its
   `mem_psram`, which includes the program's code). Run `vtdump -m 1 1`,
   `vtdump -m 25 80` and `vtdump -m 50 160` with `</dev/null`; the difference
   from the 1x1 run is the screen's cost. Expected about 40 bytes a cell,
   twice with the alternate screen: ~160 KB for 25x80.
6. **Battery file `test/board/vterm.t`** (no card needed):
   - `printf 'hello\r\nworld' | /sys/tests/vtdump 3 10` -> `hello`, `world`,
     an empty row, `cursor 2,6`.
   - `printf '\033[2J\033[3;5Hhi' | /sys/tests/vtdump 5 20` -> row 3 is
     `    hi`, `cursor 3,7`.
   - wrap and scroll: 25 characters into `3 10`.
   - UTF-8 and a wide character: `printf 'a\344\270\255b'` (`a中b`) into
     `2 10` -> `a中b`, `cursor 1,5`.
   - `-a`: `printf '\033[1;31mX\033[0mY'` -> `attr 1,1-1 bold fg=1`.
   - big: `printf x | /sys/tests/vtdump 50 160` prints 50 rows (count with
     `wc -l` = 51 with the cursor line).
   - errors: `vtdump 0 10`, `vtdump 3` -> usage, exit 2.
   Run it alone: `BOARD_TEST_ARGS="vterm" make board-test`.
   Add `vterm.t` to `.claude/COVERAGE.md` (DEVELOP's narrow exception for the
   coverage list; otherwise leave it to DOCUMENTATION).
7. **Module file** (new module: first task of the series). Create
   `.claude/modules/apps/vterm.md`: what it is, where it lives, the decisions
   above (pointer to DECISIONS "libvterm (15.1)"), the memory figure, users
   to come (9.3, 8.12), and a **Code map**: `sdk/vterm/` (upstream, unchanged;
   list `include/`, `src/`, `README.ace`), `sdk/vterm/test/test_vterm.c`,
   `programs/tests/vtdump/vtdump.c`, `test/board/vterm.t`. Add one line to
   the module index in `.claude/design.md`.
8. Annotate 15.1 and 15.2 in `.claude/TASKS.md` as implemented (DEVELOP's
   commit), and delete this plan file in the same commit.

## Tests to run before committing
- `make test` (host, includes `test_vterm`).
- `make` (firmware with `vtdump` in the ROM) and `make test-sdk` (both recipes).
- `BOARD_TEST_ARGS="vterm" make board-test` (takes `TEST.lock`).

## Left open
- Peak memory per screen, if no tool shows it (step 5): note it as an open
  question rather than build a tool.
- Whether 9.3 keeps libvterm's screen layer or uses the state layer with its
  own cell store: decided when planning 9.3 (the screen layer is the default).
- Upstream's own test suite on the host (needs Perl): not wired; revisit only
  if a port bug ever points at libvterm itself.
