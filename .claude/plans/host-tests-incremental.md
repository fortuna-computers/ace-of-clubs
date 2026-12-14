# Plan 1.8: incremental, parallel host tests

## Goal

Make `make test` (in `kernel/`) take seconds after a small change instead of ~2 minutes (100-185 s per run measured
in the 2026-12-13 queue, 2-3 runs per item, on the Pi's 4 cores). Today `test` is one long recipe in `kernel/Makefile`
(`test:` target, ~180 lines): every run recompiles every test, the 31 `sdk/ui/ui_*.c` sources are compiled once per
ui test (17 times), all of `sdk/vterm/src/*.c` is rebuilt, and `test-sdk` deletes its build folder and reconfigures
CMake. Everything runs serially, on one core.

Decision entry: DECISIONS "Incremental host tests (1.8)". No new tool: GNU make, `cc` and the existing scripts only.

## Decisions (what the code needs beyond the entry)

- File: `test/host.mk`, run as a sub-make **with cwd `kernel/`**, so every source path in it stays as written in
  today's recipe (`../sdk/ui/...`, `drivers/tty/...`). `kernel/Makefile` keeps `HOST_BUILD`, `liblua.a`'s rule
  may move into `host.mk`, and its `test` target becomes:
  ```
  J ?= $(shell nproc)
  test:
  	@$(MAKE) --no-print-directory -s -j$(J) -f ../test/host.mk HOST_BUILD=$(HOST_BUILD) test
  test-all:
  	rm -f $(HOST_BUILD)/*.ok $(HOST_BUILD)/sdk.ok
  	@$(MAKE) --no-print-directory test
  ```
  (Exact shape is DEVELOP's; the interface is `make test`, `make test-all`, `J=<n>`.) Add `test-all` to `.PHONY`.
- **Tests as data.** One block per test: its sources, extra flags and libraries, e.g.
  ```
  TESTS += test_path
  test_path_SRC   = lib/test/test_path.c lib/path.c
  test_path_FLAGS = -I .
  ```
  plus one generic rule set made with `define`/`$(eval)` (or pattern rules) that compiles the sources to objects
  under `$(HOST_BUILD)/obj/<test>/`, links `$(HOST_BUILD)/<test>`, and runs it into a stamp. Keep the per-test
  flags exactly as today (`-std=c2x`, `-D_DEFAULT_SOURCE`, `-D_POSIX_C_SOURCE=...`, `-Wno-nonnull-compare`,
  `-Wl,--wrap=poll`, `-lm -ldl`). The base `HOST_CFLAGS` stays `-std=c11 -Wall -Wextra -Werror -g`; add only
  `-MMD -MP` and `-include` the `.d` files.
- **Shared libraries**, each built once with the flags its users have today:
  - `$(HOST_BUILD)/libui.a`: `$(UI_HOST_SRC)`, `../sdk/wm/wm_proto.c`, `../sdk/fortuna_client/fortuna_client.c`, with
    the ui loop's flags (`-std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/test -I ../sdk/wm -I ../sdk/fortuna_client`).
  - `../sdk/ui/test/fake_backend.c` is compiled once to an object and linked **as an object, not in the archive**
    (it defines `__wrap_poll`; an archive member is only pulled in for a symbol already undefined, which makes
    `--wrap` fragile).
  - `$(HOST_BUILD)/libvterm.a`: `../sdk/vterm/src/*.c` with `VTERM_HOST_CFLAGS` (as today).
  - `liblua.a` as today (its loop may become per-object rules; optional).
  - `test_lui` (today `-std=gnu2x`) and `test_ui_term` (extra `-I ../sdk/ui/term`, vterm) link `libui.a`. If either
    fails to build or pass with it, that test compiles its own ui objects instead and the commit says why.
  - Every other test compiles its own few sources (cheap; flags differ between tests).
- **Stamps.** Running a test writes `$(HOST_BUILD)/<test>.ok`; the stamp's prerequisites are the binary plus any
  input the test reads: `test_lui` its `../programs/lualib/ui.so/test/*.lua` (passed as arguments, as today); the
  `python3 -B tools/test_screenshot.py` check depends on `tools/test_screenshot.py` and `tools/screenshot.py`; the
  examples checker self-test (`python3 ../test/examples/check.py --self-test --build ...`) on `../test/examples/check.py`;
  `-fsyntax-only` of `vtdump.c` on that file. Grep each test source for files it opens (e.g. `test_settings.c` reads
  a `.conf`) and list those as prerequisites too.
- **Output.** The run rule writes the test's stdout+stderr to `$(HOST_BUILD)/<test>.log`. Pass: print
  `PASS <test>`, touch the stamp. Fail: print `FAIL <test>`, `cat` the log, delete the stamp, exit non-zero (so make
  stops with an error; under `-j` other jobs finish, that's fine). At the end print one line:
  `host tests: <n> ran, <m> up to date` (count stamps touched in this run, e.g. by listing `.ok` files newer than a
  start marker; DEVELOP's choice, keep it simple).
- **`test-sdk`** keeps its body (cmp of make vs CMake builds, Lua header cmp, skip without the toolchain) but runs
  only when its stamp `$(HOST_BUILD)/sdk.ok` is older than any of: `../sdk/example/**`, `../sdk/ace.mk`,
  `../sdk/ace-program.cmake`, `../sdk/include/**`, `../sdk/symbols.txt`, `../sdk/lua/*.h`, `../programs/lua/{lua,luaconf,lauxlib,lualib}.h`.
  When skipped for lack of a toolchain it prints the same skip line and writes **no** stamp. It stays callable alone
  as `make test-sdk`.
- `make clean` already removes `build/` (`BUILD_DIR`); check that `build/host` is under it, else add it.

## Steps

1. **Snapshot the old list first.** Before editing, extract the tests the current recipe runs (it changes often;
   the queue may have added some since this plan, e.g. `test_ui_md_doc`), e.g.
   `make -n test | grep -o 'build/host/test_[a-z0-9_]*' | sort -u > /tmp/.../old.txt`, plus the non-binary checks
   (screenshot script, vtdump syntax check, check.py self-test, test-sdk). Time a full old run (`time make test`).
2. Write `test/host.mk`: variables, the generic rules, the libraries, then one block per test in the order of the
   old recipe. Header comment: what the file is, that it runs with cwd `kernel/`, and how to add a test (one block).
3. Replace `kernel/Makefile`'s `test` recipe with the sub-make call; add `test-all` and `J`; move or keep
   `UI_HOST_SRC`, `HOST_CFLAGS`, `VTERM_HOST_CFLAGS`, `liblua.a` (they belong in `host.mk` unless `kernel/Makefile`
   still uses them elsewhere: grep).
4. Verify (below), then docs, then commit.

## Tests (all must hold before the commit)

1. **Same tests.** `make -n -f ../test/host.mk ...` (or the new run's PASS lines) lists exactly the names in
   `old.txt`, plus the non-binary checks. Diff the two lists; no test lost.
2. **All pass** from a clean `build/host` (`rm -rf build/host; make test`), with the ESP-IDF env loaded (so
   test-sdk runs) and once without it (test-sdk prints its skip line, the rest passes).
3. **Incremental.** A second `make test` with no change runs nothing (`0 ran`) in a few seconds. `touch
   sdk/ui/ui_tree.c` reruns `libui.a` and only the tests that link it. `touch lib/path.h` (or whichever header
   `test_path` includes) reruns only its dependents. `touch programs/lualib/ui.so/test/<one>.lua` reruns `test_lui` only.
4. **Failure is loud.** Temporarily add `assert(0);` to the top of one test's `main` (e.g. `lib/test/test_path.c`):
   `make test` exits non-zero, prints `FAIL test_path` and the assert message from its log; the next `make test`
   runs it again (no stamp). Revert.
5. **`test-all`** reruns every test. **`J=1`** works (serial).
6. Times: cold run, no-change run, one-ui-source-touched run, before and after. Put them in the commit message.

No board test: nothing on the board changes.

## Docs (same commit)

- `doc/internals/build.md`, "Tests": `make test` is incremental and parallel (stamps; `make test-all` reruns
  everything; `J=<n>` sets the jobs), the per-test log in `build/host/<test>.log`, and how to add a host test (a
  block in `test/host.mk`). Its command table row may add `make test-all`.
- `.claude/modules/apps/ui.md`, "Host tests" bullet under "Adding a widget": replace "add the name to the explicit
  list in `kernel/Makefile`'s `test` loop" with "add a block to `test/host.mk` linking `libui.a` and `fake_backend.o`".
- Grep `.claude/skills/` and `doc/` for `kernel/Makefile` + test wording and fix what points at the old loop.

## Open

- Whether `test_lui` / `test_ui_term` can share `libui.a` (see Decisions); decided by trying.
