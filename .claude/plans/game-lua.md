# Plan: Lua binding `game.so` (9.17g1)

## Goal

`require "game"` gives Lua scripts the game library in LÖVE's shapes: callbacks in the `game` table, `game.graphics`, `game.keyboard`, `game.mouse`, `game.timer`, `game.window`, `game.event`, and `game.run()` to open the window and run the loop. Works under plain `lua` (the script ends with `game.run()`); the runner `/sys/game` is 9.17g2. After 9.17a, e2 and f2 (the whole C API exists).

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library (9.17)" (Lua) and "Game library: full screen, card features, Lua (9.17b-g)" (Lua). Model to copy: the `ui` binding (`programs/lualib/ui.so/`, host tests in its `test/`, board test `test/board/uilua.t`; `kernel/main/rom.cmake:63` links `ACE_UI` into it: do the same with `ACE_GAME`). What the code needs beyond them:

- Files: `programs/lualib/game.so/lgame.c` (module, `game.run`, callbacks, `window`, `event`, `timer`), `lgame_graphics.c` (`game.graphics`, images, quads), `lgame_input.c` (`keyboard`, `mouse`, the key-name table), `lgame.h`; host tests `test/test_lgame.c` + `test/*.lua` (as `ui.so/test/`, over `sdk/game/test/fake_backend.c`).
- `game.run()`: calls `game.conf(t)` if defined (`t.title` default the script's file name without `.lua`, `t.fullscreen` false, `t.fps` 60, `t.toggle` true), `game_open`, `game.load()`, then `game_run` with update/draw/event that call the Lua callbacks; returns when the loop ends (after `game_close`). A Lua error inside a callback: `game_close()`, then the error is raised again from `game.run` with a traceback (`luaL_traceback`), so `lua` prints it and exits 1. `game.run` twice at once: error.
- Callbacks (all optional): `load()`, `update(dt)` (dt = 1/fps, fixed), `draw()`, `keypressed(key)`, `keyreleased(key)`, `mousepressed(x, y, button)`, `mousereleased(x, y, button)` (button 1 left, 2 right, 3 middle: LÖVE's numbering), `mousemoved(x, y)`, `wheelmoved(dy)`, `focus(f)`, `quit()` (return true to stay; otherwise the loop ends: `GAME_EV_QUIT` and `game.event.quit()`).
- `game.graphics`: `setColor(c)`/`getColor()` (0-15; state used by the shapes and `print`), `setBackgroundColor(c)`, `clear([c])` (default the background color), `rectangle(mode, x, y, w, h)`, `circle(mode, x, y, r)`, `polygon(mode, x1, y1, ...)` (mode `"fill"` or `"line"`), `line(x1, y1, x2, y2, ...)` (a polyline: one `game_line` per segment), `points(x1, y1, ...)`, `print(text, x, y [, font])` (fg the current color, transparent bg), `newImage(path)` (an image object: `:getWidth()`, `:getHeight()`, `:getDimensions()`, `:release()`; the slot is freed by the GC too), `newQuad(x, y, w, h)`, `draw(image, [quad,] x, y [, opts])` (opts `{flipx = true, flipy = true, rotate = 0|90|180|270}`), `scroll(dx, dy [, color])`, `getDimensions()` (320, 240). Bad arguments raise Lua errors naming the function and argument (`luaL_argerror`).
- `game.keyboard.isDown(name, ...)` (true if any is held). Key names: LÖVE's (`"a"`-`"z"`, `"0"`-`"9"`, `"space"`, `"return"`, `"escape"`, `"backspace"`, `"tab"`, `"up"`/`"down"`/`"left"`/`"right"`, `"lshift"`/`"rshift"`, `"lctrl"`/`"rctrl"`, `"lalt"`/`"ralt"`, `"f1"`-`"f12"`, `"insert"`, `"delete"`, `"home"`, `"end"`, `"pageup"`, `"pagedown"`, and the punctuation keys by their character), from one HID→name table in `lgame_input.c` (unknown HID codes: `"unknown"`); `isDown` with an unknown name: error.
- `game.mouse.getPosition()`, `game.mouse.isDown(button)`. `game.timer.getFPS()`, `getTime()` (seconds, float, from `game_ticks`), `getDelta()` (1/fps). `game.window.setFullscreen(on)` (`true`, or `nil, message` on failure), `getFullscreen()`. `game.event.quit()`.

## Steps

1. The module files; `rom.cmake` (as `ui.so`, line 63); `make test` wiring of the host test (as `ui.so/test/test_lui.c`).
2. Host tests (below).
3. Board: `programs/tests/gamelua.lua` (starts `/sys/wm` itself like `uilua.lua`), `test/board/gamelua.t` (`% needs card`), `test/board/README.md`'s table.
4. Docs: `doc/game/lua.md` (the reference: every callback and function; differences from LÖVE in a short list: colors are palette indexes, fixed dt, no `love.graphics.push/pop`, no shaders; sound comes in 9.17h5, [`game-lua-audio.md`](game-lua-audio.md)); `doc/developer/lua/README.md` lists the module; `doc/game/README.md` page list. `.claude/modules/apps/game.md` Code map: `programs/lualib/game.so/`. `.claude/COVERAGE.md`.
5. TASKS.md: 9.17g1 done; delete this plan in the same commit.

## Tests

- Host (Lua scripts over the fake backend): `game.conf` sets title/fps/fullscreen (the fake sees them); `load` once before the first `update`; 3 steps' time → 3 `update(dt)` with dt = 1/60; `draw` drawing a filled rectangle in color 4 queues `fc_rect`'s bytes; `setColor` out of 0-15: error; `keypressed("left")` for HID Left, `"unknown"` for an unmapped code; `isDown("left", "a")` with "a" held: true; `isDown("nosuchkey")`: error; mouse buttons 1/2/3 from 0/1/2; `quit` returning true keeps the loop; an error in `update`: `game.run` raises with the message and a traceback, and the fake saw `game_close`; `newImage` on a missing file: error naming the path; a released image can't be drawn (error); quad + flips reach `game_image_ex` with the right sub-region and flags.
- Board (`gamelua.lua`, under the WM): `require "game"`; a script with conf/load/update/draw runs 1 s and quits from `update` via `game.event.quit()`: update ran ~60 times, draw > 0, no error; `newImage` of an FVB in `/sys` (or one written to `/tmp` first), draw it; `setFullscreen(true)` then `(false)`: both `true`.
- By hand: a short LÖVE-style script (the tutorial's Catch, translated) plays.

## Open

- None.
