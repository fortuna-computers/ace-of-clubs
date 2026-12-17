# tl

The Teal compiler: type-checks Teal (a typed dialect of Lua), turns it into Lua, and runs it.

## Synopsis

```
tl check FILE...
tl gen FILE...
tl run FILE [args]
tl --version
```

## Description

`tl` is upstream's Teal compiler (version 0.24.8), written in Lua: `/sys/sh/tl`
is a script run by [lua](lua.md), and the compiler itself is the module `tl`
(`/sys/lualib/tl.lua`, installed as bytecode). Teal is Lua with type
annotations; `tl gen` removes them and leaves plain Lua 5.5.

| Command | Meaning |
|---|---|
| `tl check FILE...` | type-check the files (and the modules they `require`); prints `Type checked FILE` when there are no errors |
| `tl gen FILE...` | write the Lua for each `FILE.tl` as `FILE.lua` beside it; stops on syntax errors only, so use `tl check` first |
| `tl run FILE [args]` | check and run a file; `args` go to its `arg` table; modules in `.tl` files are found like `.lua` ones |
| `tl --version` | print the compiler's version |

Run `tl --help` (or `tl COMMAND --help`) for the other options, such as
`--global-env-def`, `--include-dir` and `--wdisable`.

## Errors

Syntax errors, type errors and warnings go to the error output, one per line
as `FILE:LINE:COLUMN: message`, between lines of `=` and `-`. The exit status is
0 when the check passed (warnings do not count), 1 when it found errors. `tl run`
exits with the program's status, or 1 when the program has type errors.

## Time and memory

The compiler is large. Measured on the board: `tl --version` takes about 0.6 s
(loading `tl.lua`; its source took 6.6 s, which is why the system keeps it as
bytecode). Checking a file needs the types of Lua's standard library. Building them
takes about 3 s on the board, so the system builds them once, when the firmware is
built, and keeps them in `/sys/lualib/tl_stdlib.luac`; `tl` loads that file in about
0.6 s instead. A check of a 60-line game takes about 3 s in all (5.7 s without the
file). If the file is missing, `tl` builds the types itself, silently; if it was made
by another version of `tl`, it also prints `tl: stdlib snapshot not used: made by tl
X, this is tl Y` first. The Lua heap peaks around 2.8 MB.
Check many files with one command: the setup is paid once.

## Examples

```sh
tl check main.tl util.tl
tl gen main.tl && lua main.lua
tl run main.tl one two
```

Declarations for the Lua libraries are in `/sys/lualib/`: `posix.d.tl`, `ace.d.tl`,
`game.d.tl`, `ui.d.tl`, `socket.d.tl` (with `socket/http.d.tl`, `socket/url.d.tl`,
`ltn12.d.tl` and `mime.d.tl`) and `ssl.d.tl` (with `ssl/https.d.tl`); `require` of
one of them is type-checked, and `tl` finds them through `package.path`. Functions that fail with `nil, message, errno` declare those
results, except the ones that return a list, whose only result is the list (so
`ipairs(ace.ps())` type-checks).

`tl` also loads `/sys/lualib/lua55.d.tl` as the global environment. It declares what
Lua 5.5 and 5.4 have and Teal 0.24.8's standard library lacks: the function `warn`.
Not yet declared: `table.create` and `collectgarbage("param", ...)`, because Teal cannot
extend its built-in `table` and `collectgarbage` from a declaration file.

On the PC, `make teal-check` (in `kernel/`) type-checks the system's Teal
declarations with the same compiler on Lua 5.5.
