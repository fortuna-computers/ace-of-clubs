# Lua

The computer comes with **Lua 5.5**, a small scripting language. The
`lua` program lives on the ROM disk, `/rom`.

## Starting it

From kshell:

    /> cd /rom
    /rom> lua
    Lua 5.5.1  Copyright (C) 1994-2026 Lua.org, PUC-Rio
    > print(2^10, 10/3)
    1024.0	3.3333333333333335
    > for i = 1, 3 do print(i, i*i) end
    1	1
    2	4
    3	9
    >

Each line you type runs at once; a line that isn't finished yet (an open
`for`, `function` or string) shows the `>>` prompt and waits for the
rest. An expression on its own shows its value (`> 6*7` prints `42`).

To leave, press **Ctrl-D** at the prompt (end of input) or type
`os.exit()`. **Ctrl-C** also stops Lua altogether (even at the prompt),
so use it for a program that hangs.

Line editing is the terminal's (Backspace, Ctrl-U; see
[the terminal](terminal.md)). There is no history with the arrow keys
yet, and a line holds at most 255 bytes.

You can also run Lua from anywhere with its full path: `/rom/lua`.

## Running a script

Write the script to the SD card (with `write` in kshell, or from your PC),
then give its **full path**, followed by its arguments:

    /rom> lua /sd/hello.lua world 42

Inside the script, `arg[1]` is `"world"`, `arg[2]` is `"42"`, `arg[0]`
is the script's path. `os.exit(n)` ends it with exit code `n`; an error
ends it with code 1 and prints the message.

Paths can be relative: a program starts in kshell's current directory,
so after `cd /sd`, `lua game.lua` runs `/sd/game.lua` and `io.open('data.txt')`
opens `/sd/data.txt`.

## Modules

`require` finds `.lua` files on `package.path`, which includes `./?.lua`:
the current directory. So with `util.lua` next to your script, after
`cd /sd`:

    local util = require('util')     -- loads /sd/util.lua

For files elsewhere, set the path first: `package.path = '/sd/lib/?.lua'`.

Modules written in C can't be loaded.

## What works and what doesn't

Everything in the Lua 5.5 manual works, with these limits:

| Function | On this computer |
| --- | --- |
| `io.open`, `io.lines`, `os.remove`, `os.rename` | Work on `/sd` (and read `/rom`). |
| `os.time`, `os.date` | Use the computer's clock. |
| `os.clock` | Seconds since the computer started: good for timing, not CPU time. |
| `io.read`, `io.write` | Read and write the terminal. |
| `os.execute`, `io.popen` | Not available (no command shell to run). |
| `io.tmpfile`, `os.tmpname` | Not available (no temporary folder). |
| `os.setlocale` | Only `"C"`. |

Very deep recursion through C functions (nested `pcall`, metamethods)
stops at 80 levels with the error "C stack overflow". Ordinary Lua
function calls can go much deeper.

The Lua 5.5 reference manual: <https://www.lua.org/manual/5.5/>.
