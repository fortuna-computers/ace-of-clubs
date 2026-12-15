-- game.graphics: what each call queues, and its argument errors.
local game = require 'game'
local g = game.graphics
local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

-- Outside a run: nothing to draw on.
raises('call game.run() first', g.rectangle, 'fill', 0, 0, 1, 1)
raises('after game.run() starts', g.newImage, '/nonexistent.fvb')
-- Argument errors come before that check.
raises('bad argument #1', g.setColor, 16)
raises('color must be 0-15', g.setColor, -1)
raises('invalid option', g.rectangle, 'solid', 0, 0, 1, 1)
assert(g.getColor() == 15)

-- Run one frame: quitting in update would skip the draw, so quit at its end.
local function run_frame(draw)
  fake.reset()
  game.update = nil
  game.draw = function() draw(); game.event.quit() end
  game.run()
end
local function frame(draw, expect)
  run_frame(draw)
  assert(fake.drawn() == expect, 'drawn bytes differ')
end

-- State: colors and the dimensions.
local w, h = g.getDimensions()
assert(w == 320 and h == 240)
frame(function()
  g.setColor(4)
  assert(g.getColor() == 4)
  g.rectangle('fill', 10, 20, 30, 40)
end, fake.rect_bytes(10, 20, 30, 40, 4, true))

-- Shapes use the current color; line mode is not filled; floats floor.
frame(function()
  assert(g.getColor() == 15, 'a run starts with the default color')
  g.setColor(7)
  g.rectangle('line', 1.9, 2.1, 3, 4)
end, fake.rect_bytes(1, 2, 3, 4, 7, false))

-- clear: the background color by default, or the given one.
frame(function()
  g.setBackgroundColor(3)
  g.clear()
  g.clear(9)
end, fake.clear_bytes(3) .. fake.clear_bytes(9))

-- line is a polyline: one segment per pair of points.
frame(function()
  g.setColor(2)
  g.line(0, 0, 10, 10, 20, 0)
end, fake.line_bytes(0, 0, 10, 10, 2) .. fake.line_bytes(10, 10, 20, 0, 2))

-- print: the current color, transparent background.
frame(function()
  g.setColor(5)
  g.print('hi', 4, 6)
  g.print('yo', 8, 9, 2)
end, fake.text_bytes(4, 6, 0, 5, 255, 'hi') .. fake.text_bytes(8, 9, 2, 5, 255, 'yo'))

-- Argument errors name the function and the argument; the rest draws something.
run_frame(function()
  raises('x, y pairs', g.line, 1, 2, 3)         -- odd count
  raises('at least 2 points', g.line, 1, 2)
  raises('at least 3 points', g.polygon, 'fill', 1, 2, 3, 4)
  raises('x, y pairs', g.polygon, 'fill', 1, 2, 3, 4, 5)
  raises('at least one', g.points)
  raises('font must be 0-4', g.print, 'x', 0, 0, 5)
  raises('radius must not be negative', g.circle, 'fill', 0, 0, -1)
  raises('number expected', g.rectangle, 'fill', 'a', 0, 1, 1)
  g.points(1, 2, 3, 4)
  g.circle('line', 50, 60, 5)
  g.polygon('fill', 0, 0, 10, 0, 5, 8)
  g.scroll(1, 0)
end)
assert(#fake.drawn() > 0)

-- Images: a 16x8 FVB file (header only; the fake backend takes any bytes).
local path = os.tmpname()
local f = assert(io.open(path, 'wb'))
f:write('FB\1\16\0\8\0\255\0', string.rep('\0', 64))
f:close()
local img, quad
game.load = function()
  raises('newImage: /nonexistent/none.fvb: ', g.newImage, '/nonexistent/none.fvb')
  raises('No such file', g.newImage, '/nonexistent/none.fvb')
  img = g.newImage(path)
  assert(img:getWidth() == 16 and img:getHeight() == 8)
  local iw, ih = img:getDimensions()
  assert(iw == 16 and ih == 8)
  assert(fake.slots() == 1)
  quad = g.newQuad(4, 2, 8, 4)
  raises('size must be positive', g.newQuad, 0, 0, 0, 4)
end
fake.reset()
game.update = nil
game.draw = function()
  g.draw(img, 5, 6)
  g.draw(img, quad, 7, 8)
  g.draw(img, quad, 9, 10, { flipx = true, rotate = 90 })
  g.draw(img, 1, 2, { flipy = true, rotate = 270 })
  raises('rotate must be 0, 90, 180 or 270', g.draw, img, 0, 0, { rotate = 45 })
  raises('bad argument #1', g.draw, 'image', 0, 0)
  game.event.quit()
end
game.run()
assert(fake.drawn() == table.concat({
  fake.image_bytes(5, 6, 0),
  fake.image_ex_bytes(7, 8, 0, false, false, 0, 4, 2, 8, 4),
  fake.image_ex_bytes(9, 10, 0, true, false, 1, 4, 2, 8, 4),
  fake.image_ex_bytes(1, 2, 0, false, true, 3),
}), 'image bytes differ')
-- game_close freed the card slot; the object still answers its size, but can't be drawn.
assert(fake.slots() == 0)
assert(img:getWidth() == 16)
fake.reset()
game.load = function()
  img = g.newImage(path)
  img:release()
  assert(fake.slots() == 0)
end
game.draw = function() raises('image was released', g.draw, img, 0, 0); game.event.quit() end
game.run()
-- An image of an earlier run is gone too.
local old
game.load = function() old = g.newImage(path) end
game.draw = nil
game.update = function() game.event.quit() end
game.run()
game.load = nil
game.draw = function() raises('image was released', g.draw, old, 0, 0); game.event.quit() end
game.run()
os.remove(path)
-- A file that is not an FVB.
local bad = os.tmpname()
f = assert(io.open(bad, 'wb')); f:write('not an image at all'); f:close()
game.load = function() raises('Invalid argument', g.newImage, bad) end
game.draw = nil
game.update = function() game.event.quit() end
game.run()
os.remove(bad)
print('graphics ok')
