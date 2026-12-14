# Interpreted language

Built-in application. See [design.md](../../design.md) for the overview.

**Lua 5.5.1**, the standalone interpreter `lua` (REPL, scripts, `-e`), built as an ordinary program into `/sys/sh/lua`. MicroPython was considered and dropped (DECISIONS, 2026-12-05).

## Now

- **Source.** Upstream `src/` of lua-5.5.1.tar.gz (lua.org, sha256 `1c4b4068d67061f2a2231ad2b5422e77acea1487ea9890f6320af614f4373dce`) copied into `programs/sh/lua/` unchanged, except: `luac.c` (the bytecode compiler, a second `main`), `lua.hpp` (for C++) and the `Makefile` are left out, and `luaconf.h`'s "Local configuration" section sets `LUAI_MAXCCALLS`. Upgrading: copy the new `kernel/` over, drop `luac.c`/`lua.hpp`/`Makefile`, redo that one section.
- **Build.** The common program rule in `kernel/main/rom.cmake`, plus `program_stack_size_lua 65536` there. Our settings are in `programs/sh/lua/lua_ace.h`, forced into every Lua file: `LUA_USE_DLOPEN` (C modules through the kernel's `dlopen`) and the search paths; no `LUA_USE_POSIX`/`LUA_USE_READLINE`. `lua_exports.map` exports only `main` and Lua's C API (`lua_*`, `luaL_*`, `luaopen_*`, 157 functions) for C modules. About 276 KB (124 KB of code; 100 KB is `.xt.prop`, which `strip` keeps).
- **Stack.** 64 KB (in PSRAM; see [processes](../kernel/processes.md)). Each nested C call (pcall, metamethod, sort comparator, parser nesting) takes ~600 bytes, so `LUAI_MAXCCALLS` is 80 (default 200): going deeper raises "C stack overflow" at about 50 KB instead of halting the chip. Measured: 48.6 KB at the worst of the deep-recursion tests. Lua-to-Lua calls don't use the C stack.
- **Libraries.** All the standard ones; what works, what doesn't and the `require` search path: `doc/user/apps/posix/lua.md`.
- **LuaSocket (task 8.13).** 3.1.0 (github.com/lunarmodules/luasocket tag v3.1.0, sha256 `bf033aeb9e62bcaa8d007df68c119c966418e8c9ef7e4f2d7e96bddeca9cca6e`): upstream `src/` unchanged in `programs/luasocket/`, our port in `programs/luasocket-port/` (forced header, shims; see `networking.md` "Network programs"), build rules in `rom.cmake`. Installed in `/sys/lualib/` in upstream's layout (`socket.lua`, `socket/core.so`, `socket/http.lua`, `mime/core.so`...). Works: TCP, UDP, IPv4/IPv6, timeouts, select, DNS by name, http, url, mime, ltn12. Not: reverse DNS (an address is its own name), Unix-domain sockets, serial; https goes through `ssl` (next entry). Its `_VERSION` says 3.0.0. Upgrade: copy the new `src/` over `programs/luasocket/`. Sizes: `socket/core.so` 36 KB, `mime/core.so` 7 KB.
- **`ssl`** (task 8.17). A LuaSec-compatible client subset over `<ace/tls.h>`: `require "ssl"`, `"ssl.https"`; `socket.http` reaches https URLs through it. Sources `programs/luassl/` (`ssl/core.so` 6 KB, `ssl.lua`, `ssl/https.lua`), installed in `/sys/lualib/`. Differences from LuaSec: [networking](../kernel/networking.md) "TLS". Test `/sys/tests/luasec.lua`.
- **C modules** (task 5.1). A module is a shared object exporting `luaopen_<name>`, built with the SDK (`ace_lua_module()`, `$(ACE_LINK_LUA_MODULE)`; sample `sdk/example/hellomod.c`). `require` loads it with the kernel's `dlopen` (see [loader](../kernel/loader.md)): each `lua` process gets its own copy, its Lua API calls bind to that process's `lua`, and it is freed when the process ends. A folder `programs/<dir>/<name>.so/` builds one into the ROM disk. Tests: `/sys/tests/dltest.lua` with the module `/sys/tests/luamod.so`.
- **Widget library module** `ui` (`/sys/lualib/ui.so`, 9.2.14; `programs/lualib/ui.so/`): `doc/developer/lua/lua-ui.md`.
- **System call modules** `posix` and `ace` (`/sys/lualib/posix.so`, `ace.so`; sources `programs/lualib/`): every function is in `doc/developer/lua/lua-posix.md` and `lua-ace.md`. Test: `/sys/tests/syscalls.lua` (run from `/sd`).
- **REPL.** `lua.c` reads lines with `fgets` (no readline), so editing is the TTY's canonical mode: Backspace, Ctrl-U, no history, 255-byte lines. Leave with Ctrl-D at the prompt (end of file: `fgets` returns NULL) or `os.exit()`. Ctrl-C ends `lua` (exit 130), even at the prompt: there are no signals, so `lua.c`'s SIGINT handler is never installed (`signal()` fails with ENOSYS).
- Speed (240 MHz, stack in PSRAM): a million-iteration arithmetic loop 1.1 s, `fib(25)` 0.34 s. With the stack in internal RAM it was the same within `os.clock`'s 10 ms.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-05, Interpreter: Lua only.** The built-in interpreted language is Lua; MicroPython is dropped. Why: Lua is plain ISO C made for embedding and runs as an ordinary program; MicroPython is a whole port with its own build and a GC that must scan Xtensa's register windows.
- **2026-12-05, Lua 5.5.1, vendored, all libraries.** Upstream `src/` copied unchanged into `programs/sh/lua/` (no download at build time); every standard library on, with what the OS can't do failing cleanly. Why: no old Lua code to keep; 5.5's compact arrays and incremental major GC suit 8 MB PSRAM and interactive programs.
- **2026-12-06, Where `require` looks.** `package.cpath` `/sd/lib/lua/?.so;/sys/lualib/?.so;./?.so`, `package.path` the same directories for `?.lua` and `?/init.lua`. Built-in modules go in `/sys/lualib/` (`/sys/sh/lua` is the interpreter), a second ROM subdirectory. Andre's choice.
- **2026-12-06, The SDK builds Lua C modules.** `ace_lua_module()` / `$(ACE_LINK_LUA_MODULE)`, Lua's headers copied into `sdk/lua/` (checked against `programs/sh/lua/` by `make test`), modules export only `luaopen_*`, the symbol check also allows `lua_*`/`luaL_*`/`luaopen_*`; `lua` exports only its C API (version script). In the ROM disk, a folder named `<name>.so` is a module. Andre's choice (SDK now).
- **2026-12-06, Lua system call modules: `posix` and `ace`.** Two built-in C modules in `/sys/lualib/`: `posix` for the standard calls Lua's `io`/`os` lack (fds, dirs, stat, spawn/wait/kill, pipes, terminal, clock), `ace` for the system's own (`ps`, mounts, eject, format, partitions, SD info, kshell, tty, gpu mode, path_resolve). Nothing Lua can already do natively; no raw SD sector access; no `fdopen`. Failures return `nil, message, errno` (as io.open); fds are userdata closed by the GC or `<close>`. Andre's choices. Function list: `.claude/modules/apps/interpreter.md`.

## Open questions

- [ ] Ctrl-C interrupting the running chunk instead of ending `lua` (needs signals: the TTY's handler would call a program's SIGINT handler).
- [ ] Line editing with history in the REPL (a readline-style library, linked into `lua`, or a module).
- [ ] Lua bindings for the OS (graphics card, audio) once those APIs exist.
- [ ] Running precompiled chunks straight from `/sys` (5.5's "fixed" binaries) to save RAM.
