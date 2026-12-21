# Games in Lua

`require "game"` gives a Lua script the game library in the shapes of
[LÖVE](https://love2d.org): callbacks stored in the `game` table, and the
functions in `game.graphics`, `game.keyboard`, `game.mouse`, `game.timer`,
`game.window` and `game.event`. It is a subset with its own names (it is not
called `love`), over the same window and card as the C library
([overview](game-overview.md), [game.h](game-h.md)). The window manager must be
running.

```lua
local game = require "game"

local x = 0
function game.update(dt)
  if game.keyboard.isDown("right") then x = x + 100 * dt end
  if game.keyboard.isDown("escape") then game.event.quit() end
end

function game.draw()
  game.graphics.clear()
  game.graphics.setColor(4)
  game.graphics.rectangle("fill", x, 100, 20, 20)
end

game.run()
```

The script ends with `game.run()`. It opens the window, runs the loop and
returns when the game ends.

Teal: `/sys/lualib/game.d.tl` declares this module, with `game.Callbacks` for a
script's callback table (see [`tl`](../user/apps/posix/tl.md)).

## Running a game

`game PATH` runs a game the LÖVE way: the script only defines callbacks, and
the program calls `game.run()` for it. `game` is already a global there. `PATH`
is a script or a folder (its `main.lua` runs; with none, its `main.tl`). The program changes to the
script's folder first, so relative image paths work, and the window's title is
the folder's or the script's name. It exits with the status `lua` would: 0
when the game ends, 1 after an error (printed with its traceback), 2 for a bad
path. See [game](../user/apps/gui/game.md). The script above, ending in
`game.run()`, still works with `lua script.lua`.

A Teal game (`main.tl`, or a `.tl` script) runs the same way, but it is
type-checked first, as `tl run` does: with a syntax or type error the game
prints `file:line:column: message` on stderr and exits with status 1 before
its window opens. Start such a script with `local game = require("game")` to
get the types of `/sys/lualib/game.d.tl`; other `.tl` files in the game's
folder can be `require`d. Loading the compiler adds a few seconds to the
start of a Teal game.

## game.run()

1. Calls `game.conf(t)` if it is defined. `t` holds the defaults; change what
   you want:

   | Key | Default | Meaning |
   |---|---|---|
   | `title` | the script's name without `.lua` | the window's title |
   | `fullscreen` | `false` | start in full screen |
   | `fps` | `60` | steps and frames a second, 1-60 |
   | `toggle` | `true` | Ctrl+Enter switches window and full screen |

2. Opens the game, then calls `game.load()` once.
3. Runs the loop: `game.update(dt)` for each step, `game.draw()` for each
   frame, and the event callbacks.
4. Returns after the game ends and is closed.

An error in a callback (or in `conf` or `load`) ends the game: it is closed
and the error is raised again from `game.run`, with a traceback, so `lua`
prints it and exits with status 1. Calling `game.run` while a game runs is an
error.

## Callbacks

All are optional.

| Callback | Called |
|---|---|
| `game.conf(t)` | before the window opens |
| `game.load()` | once, before the first `update` |
| `game.update(dt)` | each step; `dt` is always `1/fps` |
| `game.draw()` | each frame, after the steps |
| `game.keypressed(key)`, `game.keyreleased(key)` | a key goes down or up (names below) |
| `game.mousepressed(x, y, button)`, `game.mousereleased(x, y, button)` | button 1 left, 2 right, 3 middle |
| `game.mousemoved(x, y)` | the pointer moved over the game |
| `game.wheelmoved(dy)` | one call per notch: 1 up, -1 down |
| `game.focus(f)` | the game got (`true`) or lost (`false`) the focus; held keys are released first |
| `game.quit()` | the window was closed; return `true` to stay |

`game.event.quit()` ends the game from code. A frame is drawn only if a step
ran in that pass, so quitting in `update` skips that frame's `draw`. The
frame is not cleared for you: start `draw` with `game.graphics.clear()`.

## game.graphics

Colors are palette indexes 0-15 (not LÖVE's floats). Coordinates are numbers
rounded down; the card clips to the 320x240 area. Drawing works only while a
game runs (in `load`, `update`, `draw` and the event callbacks). A bad
argument raises an error that names the argument.

| Function | Does |
|---|---|
| `setColor(c)`, `getColor()` | the color shapes and `print` use (default 15) |
| `setBackgroundColor(c)` | the color `clear()` and `scroll` use (default 0) |
| `clear([c])` | fills the area with `c`, or the background color |
| `rectangle(mode, x, y, w, h)` | `mode` is `"fill"` or `"line"` |
| `circle(mode, x, y, r)` | |
| `polygon(mode, x1, y1, x2, y2, x3, y3, ...)` | at least 3 points |
| `line(x1, y1, x2, y2, ...)` | a polyline through the points |
| `points(x1, y1, ...)` | single pixels |
| `print(text, x, y [, font])` | `font` 0-4 (0 is 7x14, 4 is 6x9), no background |
| `newImage(path)` | an FVB image, as an object |
| `newQuad(x, y, w, h)` | a region of an image |
| `draw(image, [quad,] x, y [, opts])` | draws an image or a region of it |
| `scroll(dx, dy [, color])` | moves what is drawn; the edge is filled with `color` |
| `getDimensions()` | 320, 240 |

`setColor`, `getColor` and `setBackgroundColor` return to their defaults at
each `game.run`.

`newImage` works once the game is open, so call it in `game.load`. An image
has `:getWidth()`, `:getHeight()`, `:getDimensions()` and `:release()`; the
collector releases it too. The card keeps images for the run: after
`game.run` returns they are gone, and drawing one is an error
(`the image was released`).

`opts` of `draw` is a table with `flipx = true`, `flipy = true` and
`rotate = 0`, `90`, `180` or `270` (clockwise). A quad is cut first, then
flipped, then rotated.

## game.keyboard, game.mouse

`game.keyboard.isDown(name, ...)` is `true` if any of the keys is held.
An unknown name is an error. The names are LÖVE's: `"a"` to `"z"`, `"0"` to
`"9"`, `"space"`, `"return"`, `"escape"`, `"backspace"`, `"tab"`, `"capslock"`,
`"up"`, `"down"`, `"left"`, `"right"`, `"lshift"`, `"rshift"`, `"lctrl"`,
`"rctrl"`, `"lalt"`, `"ralt"`, `"lgui"`, `"rgui"`, `"f1"` to `"f12"`,
`"insert"`, `"delete"`, `"home"`, `"end"`, `"pageup"`, `"pagedown"`, and the
punctuation keys by their character (`"-"`, `"="`, `"["`, `"]"`, `"\\"`,
`";"`, `"'"`, `` "`" ``, `","`, `"."`, `"/"`). A key with no name reaches
`keypressed` as `"unknown"`.

`game.mouse.getPosition()` returns x and y in game coordinates (the last known
place); `game.mouse.isDown(button)` takes 1, 2 or 3.
`game.mouse.setVisible(show)` hides (`false`) or shows (`true`) the pointer
while the game is full screen ([game_pointer](game-h.md#input)). It is hidden
by default: a game played with the mouse calls `game.mouse.setVisible(true)`.

## game.timer, game.window, game.event

| Function | Does |
|---|---|
| `game.timer.getFPS()` | frames drawn in the last whole second |
| `game.timer.getTime()` | seconds since the game opened, as a float |
| `game.timer.getDelta()` | the step, `1/fps` |
| `game.window.setFullscreen(on)` | `true`, or `nil` and a message when it fails (no focus, card busy, no memory) |
| `game.window.getFullscreen()` | whether the game is full screen now |
| `game.event.quit()` | ends the game |

Ctrl+Enter does the same as `setFullscreen` unless `conf` turned it off; in
full screen, Ctrl+Alt+Backspace leaves and ends the program.

## game.audio

Sound, over the C library's Sound calls ([`audio.md`](audio.md)). Sources are
LÖVE-shaped. Sound needs a running game: call these from `game.load` or later.
Calls that can fail for lack of audio return `nil, message`; the constructors
raise, naming the file or the tune's error.

| Function | Does |
|---|---|
| `game.audio.beep()` | The system beep. `true`. |
| `game.audio.newSource(path, type)` | `type` is required: `"static"` loads a WAV or MP3 whole (a Source you can `:play` many times, overlapping); `"stream"` plays the file (WAV, MP3 or MOD) as the music, opened at `:play`. |
| `game.audio.newSfx{...}` | A synth effect (static). Fields: `wave` (`"square"` default, `"sine"`, `"triangle"`, `"noise"`), `freq` (Hz, 440), `to` (Hz: slide to it over `length`), `length` (seconds, 0.1; 0 = held until `:stop()`), `volume` (0-1, 1), and the envelope `attack`, `decay`, `release` (seconds) and `sustain` (0-1): give any and the others default to 5 ms, 0, 50 ms and 1. |
| `game.audio.newTune(mml)` | An MML tune ([`audio.md`](audio.md)) as a stream Source; a bad tune raises here with the `mml:` message. |
| `game.audio.setMusicVolume(v)` | Music volume, 0-1. |
| `game.audio.pause(on)` | Pauses the music and the voices (for the game's own pause). |

Source methods:

| Method | Does |
|---|---|
| `:play()` | `true`, or `nil, message`. Static: a new note or voice at each call. Stream: starts the music, replacing the current one. |
| `:stop()` | Sfx: releases its last note. Stream: stops the music if this Source started it. A sample: nothing. |
| `:setVolume(v)`, `:getVolume()` | 0-1. Static: used by the next `:play`. Stream: applies to the music now. |
| `:setLooping(b)`, `:isLooping()` | Streams only; on a static Source `setLooping` raises "looping needs a stream source". Takes effect at the next `:play`. |
| `:isPlaying()` | Stream: this Source's music is playing. Sfx: its last note has not ended (by the clock). Sample: always `false`. |

A Source is freed when collected (a sample's memory, a stream's music). The
sounds are gone at the end of `game.run`.

## Example

Catch (the [tutorial](game-tutorial.md)'s game) for `game`: move the paddle with
the arrow keys and catch the stars. It is on the device as
`/sys/demos/catch/main.lua`; run it with `game /sys/demos/catch`.

```lua
local W, H = 320, 240
local paddle, stars, score, lives, since

local function reset()
  paddle, stars, score, lives, since = 140, {}, 0, 3, 0
end

function game.load()
  game.graphics.setBackgroundColor(1)
  reset()
end

function game.update(dt)
  if game.keyboard.isDown("escape") then game.event.quit() return end
  if lives == 0 then return end
  if game.keyboard.isDown("left") then paddle = math.max(0, paddle - 200 * dt) end
  if game.keyboard.isDown("right") then paddle = math.min(W - 40, paddle + 200 * dt) end
  since = since + dt
  if since > 0.8 then
    since = 0
    stars[#stars + 1] = { x = math.random(8, W - 8), y = 0 }
  end
  for i = #stars, 1, -1 do
    local s = stars[i]
    s.y = s.y + 90 * dt
    if s.y >= H - 16 then
      if s.x >= paddle and s.x <= paddle + 40 then score = score + 1
      else lives = lives - 1 end
      table.remove(stars, i)
    end
  end
end

function game.keypressed(key)
  if key == "return" and lives == 0 then reset() end
end

function game.draw()
  local g = game.graphics
  g.clear()
  g.setColor(14)
  for _, s in ipairs(stars) do g.circle("fill", s.x, s.y, 4) end
  g.setColor(10)
  g.rectangle("fill", paddle, H - 12, 40, 8)
  g.setColor(15)
  g.print("Score " .. score .. "  Lives " .. lives, 4, 4, 0)
  if lives == 0 then g.print("Game over - Enter restarts", 80, 110, 0) end
end
```

## Differences from LÖVE

- Colors are palette indexes 0-15.
- `dt` is fixed (`1/fps`); there is no `love.timer.step`.
- The frame is not cleared before `draw`.
- No `push`/`pop`, transforms, shaders, canvases or fonts objects: `print`
  takes one of the card's five fonts.
- Images are FVB files, not PNG; there is no image data.
- Sound is `game.audio` below: `newSfx` and `newTune` are ours (synth effects
  and MML tunes), there is no positional audio and no `love.sound`.
