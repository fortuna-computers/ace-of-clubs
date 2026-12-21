# Example: a game in Lua

A small game in about thirty lines: a square you steer with the arrow keys and
a coin to catch. The script only defines callbacks; `game.run()` opens the
window and runs the loop. Run it with `lua catch.lua`, or with the
[`game`](../../user/apps/gui/game.md) program, which also takes a folder with a
`main.lua`. The whole story of the library is in [Games in Lua](../../game/game-lua.md)
and the [tutorial](../../game/game-tutorial.md); the same game in C is in the
tutorial.

## Example

```lua
local game = require "game"

local W, H, SIZE = 320, 240, 16
local px, py = 152, 112
local coin = { x = 40, y = 40 }
local score = 0

local function overlaps(a, b)
  return a.x < b.x + SIZE and b.x < a.x + SIZE and a.y < b.y + SIZE and b.y < a.y + SIZE
end

function game.update(dt)
  local k = game.keyboard.isDown
  if k("left") then px = px - 120 * dt end
  if k("right") then px = px + 120 * dt end
  if k("up") then py = py - 120 * dt end
  if k("down") then py = py + 120 * dt end
  px = math.max(0, math.min(W - SIZE, px))
  py = math.max(0, math.min(H - SIZE, py))
  if overlaps({ x = px, y = py }, coin) then
    score = score + 1
    coin.x, coin.y = math.random(0, W - SIZE), math.random(0, H - SIZE)
  end
  if k("escape") then game.event.quit() end
end

function game.draw()
  game.graphics.clear()
  game.graphics.setColor(14)
  game.graphics.rectangle("fill", coin.x, coin.y, SIZE, SIZE)
  game.graphics.setColor(15)
  game.graphics.rectangle("fill", px, py, SIZE, SIZE)
  game.graphics.print("score " .. score, 4, 4)
end

game.run()
```
