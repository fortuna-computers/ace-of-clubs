# libvterm (`sdk/vterm/`)

Tasks 15.1 and 15.2. Paul Evans' libvterm 0.3.3 (MIT), the escape-sequence parser and screen model for the GUI terminal (9.3) and the SSH client (8.12). Settled choices: DECISIONS "libvterm (15.1)".

- Vendored unchanged and compiled into each program that lists `ACE_VTERM` (`sdk/ace.mk`, `sdk/ace-program.cmake`, `kernel/main/rom.cmake`), like `sdk/ui`. Not a kernel ABI, not a `.so`.
- Upstream warns under `-Wall -Wextra`: `vtdump` builds with `-w` (the recipes have no per-source flags), the host test builds the library without warnings.
- Allocates with the program's `malloc` (PSRAM). Measured with `vtdump -m`: ~75 bytes a cell for both screens; 25x80 about 147 KB, 50x160 about 583 KB (above the 44 KB of the 1x1 program).
- No Lua binding; upstream's Perl test suite is not wired in.
- Users to come: 9.3 (`term`), 8.12 (SSH).

## Code map

- `sdk/vterm/` (upstream, unchanged): `include/vterm.h`, `include/vterm_keycodes.h`, `src/*.c` (parser, state, screen, pen, encoding, unicode, keyboard, mouse, vterm), `src/*.inc` tables, `LICENSE`; `README.ace` is ours (version, source, memory).
- `sdk/vterm/test/test_vterm.c`: host tests (`make test`), one function per case: text, wrap, scroll, cursor, erase, region, insert/delete, SGR, UTF-8, split sequences, alternate screen, replies, resize, damage callback, alloc/free.
- `programs/tests/vtdump/vtdump.c`: `vtdump [-a] [-m] ROWS COLS`, stdin through a terminal, prints the screen and cursor.
- `test/board/vterm.t`: the board battery file (13 checks).
