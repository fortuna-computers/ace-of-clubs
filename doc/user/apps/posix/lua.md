# lua

The Lua 5.5 interpreter, with all the standard libraries.

## Synopsis

```
lua [options] [script [args]]
```

## Description

Without a script, `lua` is an interactive prompt. With one, it runs the file
with `args` in the global `arg`.

| Option | Meaning |
|---|---|
| `-e STAT` | run the statement `STAT` |
| `-i` | enter the prompt after running the script |
| `-l MOD`, `-l G=MOD` | `require` a module, into a global |
| `-v` | print the version |
| `-E` | ignore `LUA_INIT`, `LUA_PATH` and `LUA_CPATH` |
| `-W` | turn warnings on |
| `--` | stop handling options |
| `-` | run standard input |

`os.execute` runs a command through `sh -c` and returns its exit status;
`io.tmpfile` and `os.clock` (CPU time) work.

## Modules

`require` finds Lua files and C modules (`.so` files) in:

1. `/sd/lib/lua/`: your own modules on the SD card (`?.lua`, `?/init.lua`, `?.so`)
2. `/sys/lualib/`: the modules built into the system
3. the current directory

`LUA_PATH` and `LUA_CPATH` override the search, as in standard Lua.

The built-in modules include `posix`, `ace` (the system's own functions),
`socket` and `ssl`: see the [Lua modules](../../../developer/lua/README.md).
Writing a C module: [developer documentation](../../../developer/README.md).

The language and the C API are described in the
[Lua 5.5 Reference Manual](../../../developer/lua/manual/README.md).

See also: [`tl`](tl.md), the Teal compiler (Lua with types; [cheatsheet](../../../developer/lua/teal.md)).

## Examples

```sh
lua -e 'print(os.date())'
lua /sd/home/script.lua one two
```
