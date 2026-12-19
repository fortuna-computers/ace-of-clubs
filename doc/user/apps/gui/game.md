# game

Runs a game written in Lua with the [game library](../../../game/lua.md).
Needs the window manager.

    game PATH

`PATH` is a Lua script, or a folder whose `main.lua` is the script (a folder
with no `main.lua` runs its `main.tl`). A `.tl` script is Teal: it is
type-checked first, and a type error stops it with status 1 before the window
opens. The script
defines `game.load`, `game.update`, `game.draw` and the other callbacks, and
does not call `game.run()`: `game` does. It changes to the script's folder
first, so a game can load its images by relative path.

Ctrl+Enter switches between a window and full screen; Escape or closing the
window ends a game that handles them (see `game.event.quit`).

| Status | Meaning |
|---|---|
| 0 | the game ended |
| 1 | an error in the script: the message and a traceback are on stderr |
| 2 | no `PATH` (`usage: game PATH`), it does not exist, a folder has neither `main.lua` nor `main.tl`, or `PATH` is a `.d.tl` file |
| 128 + n | the game was killed by signal n |

Extra arguments are an error for now. Sample games are `/sys/demos/catch` and, in Teal, `/sys/demos/catchtl`.
