# 12.2a Documentation skeleton and the example check

## Goal
Lay out the new `doc/` tree (folder `README.md`s only), move the board-testing how-to
out of `doc/`, and add `make examples-test`, which checks the inline code examples of
`doc/`. The pages themselves are written by 12.2b-12.2i (`docs-pages.md`).

## Decisions
DECISIONS "Documentation standard (12.2)"; the rules are in `.claude/DOCUMENTATION.md`
(read it first). This plan adds only:
- The checker is a Python 3 script, `test/examples/check.py` (Python is already used by
  the board battery; no new dependency). Make target `examples-test` in `kernel/Makefile`,
  next to `test-sdk`. It is **not** part of `make test`.
- Like `test-sdk`, it prints "skipped" and exits 0 when `xtensa-esp32s3-elf-gcc` is not
  on `PATH`.

## Steps
1. **Tree.** Create these folder `README.md`s. Each has a title, a few lines of
   introduction, and the ordered list of its children: subfolders as links; pages not
   written yet as plain text items marked "(to be written)". The task that writes a page
   turns its item into a link.
   - `doc/README.md`: what the documentation is and the three parts, linked.
   - `doc/user/README.md`: overview, getting-started, files, configuration, network,
     `apps/`, kshell, oddities.
   - `doc/user/apps/README.md`: `gui/`, `shell/`, `posix/`. Each of the three has a
     `README.md` too (`doc/user/apps/gui/`, `.../shell/`, `.../posix/`).
   - `doc/developer/README.md`: getting-started-sdk, `posix/`, `ace/`, `lua/`, `gui/`,
     `examples/`, each with a `README.md`.
   - `doc/internals/README.md`: hardware, kernel-overview, boot, memory, processes,
     filesystems, ipc, `drivers/`, `modules/`, graphics-card, networking, build. `drivers/`
     and `modules/` get a `README.md`.
   The lists of leaf pages in the subfolders are left to the tasks that write them.
2. **Board testing.** Merge `doc/board-testing.md` into `test/board/README.md` as a
   section "Running it by hand" (drop what the README already says), and delete the
   file. (`.claude/COVERAGE.md` already points to the new section.)
3. **Checker** `test/examples/check.py`:
   - Walks `doc/**/*.md`. Inside a section whose heading text is "Example" or "Examples"
     (any level; the section ends at the next heading of the same or a higher level), it
     takes every fenced block whose info string is exactly `c` or `lua`. `c fragment`,
     `lua fragment`, `sh` and other blocks are skipped.
   - C: writes each block to a temp file and builds it with the SDK's make recipe
     (`sdk/ace.mk`, `$(ACE_LINK)`), like `test-sdk` builds `sdk/example`. A block that
     includes `ui.h` or `wm_client.h` links the GUI libraries the same way the SDK
     documents for GUI programs (`sdk/README.md` "GUI programs": `$(ACE_WM_CLIENT)`, `$(ACE_UI)`, `$(ACE_UI_TERM)`). The symbol check comes
     with the recipe, so an example calling something the kernel doesn't export fails.
   - Lua: parses each block (load only, no run) with a host build of our Lua from
     `programs/lua/` (the core files plus a tiny driver that calls `luaL_loadfile`). If
     that build needs changes to `programs/lua/`, stop and report instead: no edits to
     the Lua sources.
   - Reports each failure as `<page>:<line>: <c|lua>: <first error line>`, prints a
     summary (`examples-test: N C, M Lua checked, K failed`), and exits 1 on any failure.
4. **Self-test.** Put one sample page under `test/examples/fixtures/` with:
   - a good C example, a good Lua example and a `c fragment`, which pass or are skipped;
   - a broken C example and a broken Lua example, which are expected to fail.
   Run it with a `--self-test` flag that checks the expected counts. `make test` runs
   that self-test (it is fast and needs the toolchain only for the C part; without the
   toolchain it checks the Lua part and the extraction only).
5. **First real example**, to prove the chain: write
   `doc/developer/examples/ex-time.md` (get and print the current time), with a C and a
   Lua example, following DOCUMENTATION.md, and link it from
   `doc/developer/examples/README.md`.

## Tests
- `make test`: still passes, now including the checker's self-test.
- `make examples-test`: passes on the real `doc/` (1 C, 1 Lua). Break the C example by
  hand (a wrong function name) and check it fails naming the page and the line; undo.
- No board tests (nothing on the board changes).

## Open
- Running the examples on the board is left out for now (DECISIONS entry).

## Commit
Delete this plan in the same commit and update 12.2a's annotation in `TASKS.md`.
