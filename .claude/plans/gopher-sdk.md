# 17.1a: the Gopher library in the SDK (`sdk/gopher/`)

## Goal
Move the terminal client's protocol parts into an SDK library both Gopher programs link. A pure move: `gopher` behaves exactly as before, and its tests pass unchanged except for paths.

## Decisions
- `.claude/modules/apps/gopher.md`, entry "Gopher GUI (17.1)", item "Shared library".
- Follow `sdk/http/` (`modules/apps/http.md`) as the pattern: flat headers in `sdk/gopher/`, included as `"gopher_url.h"` etc., with `-I $(ACE_SDK)/gopher` added to the SDK's include list in `sdk/ace.mk:40` and `sdk/ace-program.cmake:54`.
- The recipe `ACE_GOPHER` = `gopher_url.c gopher_menu.c gopher_hist.c gopher_net.c` + `ACE_UTIL_NET`, in both `sdk/ace.mk` (next to `ACE_HTTP`, line ~91) and `sdk/ace-program.cmake` (~104), with the same kind of comment.
- `gopher_menu.h` today mixes protocol and terminal display. The display helpers `gopher_chars`, `gopher_clip`, `gopher_tail`, `gopher_wrap_next`, `gopher_find` (`programs/sh/gopher/gopher_menu.c:241-300`, with `is_cont`) move to a new `programs/sh/gopher/gopher_text.[ch]` in the terminal client. Everything else in `gopher_menu.[ch]` (parse, free, bytes, types, labels, selectable, line URL, menu line) moves to the SDK unchanged.
- `gopher_net.c`'s fetch already takes a `cancel_fd` and a sink (`gopher_net.h`); no API change. `GOPHER_ITEM_MAX` stays 1 MB.
- No new behavior, no renames of functions or types.

## Steps
1. `git mv` `gopher_url.[ch]`, `gopher_menu.[ch]`, `gopher_hist.[ch]`, `gopher_net.[ch]` from `programs/sh/gopher/` to `sdk/gopher/`.
2. Split the display helpers out into `programs/sh/gopher/gopher_text.[ch]` (header comment: "gopher: display helpers for the terminal, pure"); include it where `gopher_view.c`/`gopher_ui.c` use them.
3. Host tests: move the protocol parts of `programs/sh/gopher/test/test_gopher.c` (URL, parse, types, history) to `sdk/gopher/test/test_gopher_lib.c`; keep the display-helper tests in `programs/sh/gopher/test/test_gopher.c` against `gopher_text.c`. Update `test/host.mk:328-331` (two entries: `test_gopher_lib` with `-I ../sdk/gopher`; `test_gopher` with `-I ../programs/sh/gopher -I ../sdk/gopher`).
4. Recipes: `ACE_GOPHER` in `sdk/ace.mk` and `sdk/ace-program.cmake`; `kernel/main/rom.cmake:77` becomes `set(program_sources_gopher ${ACE_GOPHER})`. If the SDK has a list of headers installed or checked (`sdk/ace.mk:124`'s wildcard list), add `$(ACE_SDK)/gopher/*.h` there.
5. Docs (same commit):
   - New `doc/developer/gopher.md`: the library's API (each header: what it does, errors, limits; `GOPHER_ITEM_MAX`, `GOPHER_HIST_MAX`/`_MEM`, the URL limits), and how to link it (`ACE_GOPHER`), following `doc/developer/http.md` and `.claude/DOCUMENTATION.md`. Add it to `doc/README.md` and `doc/developer/README.md`/`libs.md` where `http.md` is listed.
   - `doc/user/apps/shell/gopher.md`: nothing changes for users; add a "See also" link to the developer page only if the page has such a section.
6. Module files: fill the Code map in `.claude/modules/apps/gopher.md` (each moved file, `gopher_text`, the tests, `ACE_GOPHER`); in `.claude/modules/kernel/networking.md:50` change the `gopher` bullet's "Pure parts (...)" to point to `sdk/gopher/` (`modules/apps/gopher.md`). Add a row to the module index in `.claude/design.md` next to "SDK HTTP library": `[Gopher](modules/apps/gopher.md) | sdk/gopher/ (URLs, menus, history, fetch) and the GUI browser gopherwin`.

## Tests
- `make test`: `test_gopher_lib` and `test_gopher` pass with the same checks as before (count them before and after the move; same total).
- `make` in `kernel/` builds; board: `BOARD_TEST_ARGS="gopher"` (`test/board/gopher.t`, 21 checks) passes unchanged.

## Open
Nothing new.
