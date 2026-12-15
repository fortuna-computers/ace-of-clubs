# 16.7b `#!` scripts in the kernel's spawn

Decision: filesystem.md DECISIONS "Executable bit (16.7)" (`.claude/modules/kernel/filesystem.md`,
`## Decisions`). Needs 16.7a (`exec-bit.md`): the script must carry the execute bit.

## Today (checked)
- Every program start goes through `proc_spawn_file(path, argc, argv, tty, stdio, pgid)`
  (`kernel/proc/proc.c:543`): `posix_spawn` (`kernel/proc/proc_spawn.c:153`, after
  `proc_resolve`) and init (`kernel/main/main.c:97`). It calls `loader_load`, which returns
  `-ENOEXEC` for anything not an ELF it can run (`kernel/loader/loader.c:93`).
- After 16.7a, `proc_spawn_file` first refuses a file without the execute bit (`EACCES`).
- Lua skips a first line starting with `#` (standard `luaL_loadfile`), so `#!/sys/sh/lua`
  scripts work as they are.

## Rules (Linux's, trimmed)
- The file starts with `#!`. The line is read up to `\n`, at most 127 bytes after `#!`; a
  longer line (no `\n` in the first 129 bytes) -> `-ENOEXEC`.
- Strip spaces and tabs after `#!`; the interpreter is the first word; everything after the
  next run of blanks, trailing blanks and a `\r` removed, is **one** optional argument (Linux:
  `#!/usr/bin/env lua -x` passes `lua -x` as one word). An empty interpreter -> `-ENOEXEC`.
- The interpreter path is used as given (absolute paths expected; a relative one resolves
  against the caller's current directory, as Linux does). Missing -> `-ENOENT`; no execute
  bit -> `-EACCES`; itself a `#!` file -> `-ENOEXEC` (no nesting); not an ELF -> `-ENOEXEC`
  from the loader.
- New argv: `interp`, [`arg`], `path` (the script's full path as spawn got it), then the
  caller's `argv[1..]`. The caller's `argv[0]` is dropped (Linux does the same).
- The process's name (the `spawn(name, ...)` argument, what `ps` shows) is the **script's**
  basename, not the interpreter's, so `ps` and the WM show `hello.lua`, not `lua`.
- `/usr/bin/env` doesn't exist: `#!/usr/bin/env lua` fails with `ENOENT`. Docs say to write
  `#!/sys/sh/lua`. (Mapping `env` is not wanted now.)

## Design
- New private file `kernel/proc/proc_shebang.[ch]`, plain C, host-tested:
  ```c
  // Parse the first bytes of a file (head, n bytes read). Returns 0 when head is not a
  // #! line (*interp left empty), 1 when it is (interp and arg filled, arg may be ""),
  // -ENOEXEC when the line is malformed or too long.
  int proc_shebang_parse(const char *head, size_t n, char interp[128], char arg[128]);
  ```
- `proc_spawn_file`: after the execute-bit check, open the file (`open`, read 130 bytes,
  `close`); if `proc_shebang_parse` returns 1: check the interpreter (`proc_stat_full`, exec
  bit, and read its first 2 bytes: `#!` -> `-ENOEXEC`), build the new argv (stack array,
  `argc + 2` entries; argv strings point at the local buffers, which `spawn` copies: check it
  does, `spawn()` in `proc.c`), and `loader_load(interp)`. The rest of `proc_spawn_file` is
  unchanged; keep it short by moving the load + stack-size part into a helper.
- Log at the boundary: `spawn %s: #! %s` at debug level; failures as today with `ESP_LOGW`.

## Steps
1. `proc_shebang.[ch]` + host test `kernel/proc/test/test_proc_shebang.c` (add it to the
   host test build the way `test_proc_env.c` is).
2. `proc_spawn_file` uses it.
3. A ROM test script: `programs/tests/shebang.lua` with `#!/sys/sh/lua` (prints its `arg[0]`
   and `arg[1..]`). It lands in `/sys/tests/` and is executable there (16.7a's ROM rule). Check
   how `rom.cmake` packs non-program files into `tests/` (the `rom_subdirs` / Lua game folders,
   `kernel/main/rom.cmake:6` and `:260`).
4. Docs, `make test`, `make board-test`.

## Tests
- Host (`test_proc_shebang.c`): not `#!` (ELF magic, text, empty, 1 byte); `#!/sys/sh/lua\n`;
  `#!  /sys/sh/lua  -e  x \n` (interp `/sys/sh/lua`, arg `-e  x`); `\r\n` ending; no `\n`
  within 129 bytes -> `-ENOEXEC`; exactly 127 bytes -> ok; `#!\n` and `#!   \n` -> `-ENOEXEC`;
  `#!/a` at end of file with no `\n` (short file) -> ok.
- Board, in `test/board/exec.t` (16.7a's file):
  - `/sys/tests/shebang.lua a b` prints the script path and `a b`.
  - Write `/sd/t/s.lua` with `printf '#!/sys/sh/lua\nprint(...)\n' > ...`, `chmod +x`, run it
    with arguments; `chmod -x` -> permission denied.
  - `#!/sd/t/nosuch` -> sh reports no such file (sh's wording for `ENOENT`).
  - `#!/sd/t/s.lua` (a script as interpreter) -> `not a program` (`ENOEXEC`).
  - `#!/sys/sh/lua -e print(42)` (one argument) prints 42 before running the script.
  - Through `system()`: `lua -e 'os.execute("/sd/t/s.lua x")'`.

## Docs (DEVELOP updates them in the same commit)
- `doc/developer/posix/spawn.md`: `#!` rules, errors, the argv shape.
- `doc/internals/processes.md`: how a program starts (the `#!` step).
- `doc/user/apps/shell/sh.md`: running scripts; `doc/developer/lua/` page for scripts (where
  `lua file` is described): `#!/sys/sh/lua` and `chmod +x`.
- `doc/user/oddities.md`: no `/usr/bin/env`; write the interpreter's full path.
- `.claude/modules/kernel/processes.md`: Code map gets `proc_shebang.[ch]`.
- `.claude/COVERAGE.md`: the new checks.

## Open
- None.
