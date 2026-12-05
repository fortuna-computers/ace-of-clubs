# Interpreted language

Built-in application. See [design.md](../../design.md) for the overview.

**Lua 5.5.1**, the standalone interpreter `lua` (REPL, scripts, `-e`), built as an ordinary program into `/rom/lua`. MicroPython was considered and dropped (DECISIONS, 2026-12-05).

## Now

- **Source.** Upstream `src/` of lua-5.5.1.tar.gz (lua.org, sha256 `1c4b4068d67061f2a2231ad2b5422e77acea1487ea9890f6320af614f4373dce`) copied into `src/rom/lua/` unchanged, except: `luac.c` (the bytecode compiler, a second `main`), `lua.hpp` (for C++) and the `Makefile` are left out, and `luaconf.h`'s "Local configuration" section sets `LUAI_MAXCCALLS`. Upgrading: copy the new `src/` over, drop `luac.c`/`lua.hpp`/`Makefile`, redo that one section.
- **Build.** The common program rule in `src/main/rom.cmake`, plus `program_stack_size_lua 65536` there. No defines of our own: without `LUA_USE_POSIX`/`LUA_USE_DLOPEN`/`LUA_USE_READLINE`, Lua is plain ISO C. About 176 KB of code.
- **Stack.** 64 KB (in PSRAM; see [processes](../kernel/processes.md)). Each nested C call (pcall, metamethod, sort comparator, parser nesting) takes ~600 bytes, so `LUAI_MAXCCALLS` is 80 (default 200): going deeper raises "C stack overflow" at about 50 KB instead of halting the chip. Measured: 48.6 KB at the worst of the deep-recursion tests. Lua-to-Lua calls don't use the C stack.
- **Libraries.** All the standard ones. Through the kernel's [symbol table](../kernel/syscalls.md): `io` and `os` work on `/sd` and `/rom` (absolute paths only: there is no per-process current directory). Not available, failing as standard C allows: `io.tmpfile`, `os.tmpname` (no `/tmp`), `os.execute` (no command processor; `os.execute()` is false), `os.setlocale` except `"C"`, `io.popen` (never in ISO C Lua). `require` loads `.lua` files on `package.path` (default `./?.lua` etc., which need a current directory: set `package.path = '/sd/?.lua'`); C modules need `dlopen`, which doesn't exist.
- **REPL.** `lua.c` reads lines with `fgets` (no readline), so editing is the TTY's canonical mode: Backspace, Ctrl-U, no history, 255-byte lines. Leave with `os.exit()`: the TTY has no end-of-file yet (Ctrl-D is not end of input). Ctrl-C ends `lua` (exit 130), even at the prompt: there are no signals, so `lua.c`'s SIGINT handler is never installed (`signal()` fails with ENOSYS).
- Speed (240 MHz, stack in PSRAM): a million-iteration arithmetic loop 1.1 s, `fib(25)` 0.34 s. With the stack in internal RAM it was the same within `os.clock`'s 10 ms.

## Open questions

- [ ] Ctrl-C interrupting the running chunk instead of ending `lua` (needs signals: the TTY's handler would call a program's SIGINT handler).
- [ ] Line editing with history in the REPL (a readline-style library; see [loader](../kernel/loader.md), shared libraries).
- [ ] Relative paths in scripts (`lua t.lua`, `require` with `./?.lua`): needs a per-process current directory.
- [ ] Lua bindings for the OS (graphics card, audio) once those APIs exist.
- [ ] Running precompiled chunks straight from `/rom` (5.5's "fixed" binaries) to save RAM.
