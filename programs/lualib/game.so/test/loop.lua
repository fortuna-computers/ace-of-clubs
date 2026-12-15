-- The loop: conf, load before update, fixed dt, quit, errors in callbacks.
local game = require 'game'
local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
  return err
end
local function reset()
  fake.reset()
  game.conf, game.load, game.update, game.draw, game.quit = nil
  game.keypressed, game.keyreleased, game.mousepressed = nil
  game.mousereleased, game.mousemoved, game.wheelmoved, game.focus = nil
end

-- conf, then load once before the first update; 3 steps = 3 updates with dt 1/60.
reset()
local order, dts = {}, {}
game.conf = function(t)
  assert(t.title == 'game' or #t.title > 0)
  assert(t.fullscreen == false and t.fps == 60 and t.toggle == true)
  order[#order + 1] = 'conf'
end
game.load = function() order[#order + 1] = 'load' end
game.update = function(dt)
  order[#order + 1] = 'update'
  dts[#dts + 1] = dt
  if #dts == 3 then game.event.quit() end
end
game.draw = function() order[#order + 1] = 'draw' end
game.run()
assert(table.concat(order, ','):find('^conf,load,update,'), table.concat(order, ','))
assert(#dts == 3 and dts[1] == 1 / 60, #dts)
assert(fake.opens() == 1 and fake.closes() == 1)

-- A game can run again after it ended; conf's fps changes dt and getDelta.
reset()
local seen
game.conf = function(t) t.fps = 30 end
game.update = function(dt)
  seen = { dt, game.timer.getDelta(), game.timer.getTime() }
  game.event.quit()
end
game.run()
assert(seen[1] == 1 / 30 and seen[2] == 1 / 30, 'dt ' .. tostring(seen[1]))
assert(type(seen[3]) == 'number')

-- conf's bad fps is an error naming game.conf; no window was opened.
reset()
game.conf = function(t) t.fps = 99 end
raises('fps must be 1-60', game.run)
assert(fake.opens() == 0)

-- A window title from conf; no window manager: the error says why.
reset()
game.conf = function(t) t.title = 'Hello' end
fake.fail_open(2)   -- ENOENT
raises('No such file', game.run)
fake.reset()

-- game.run inside a callback: already running.
reset()
game.update = function()
  local ok, err = pcall(game.run)
  assert(not ok and err:find('running already', 1, true), tostring(err))
  game.event.quit()
end
game.run()

-- quit(): returning true keeps the loop; otherwise it ends.
reset()
local quits, updates = 0, 0
game.update = function()
  updates = updates + 1
  if updates == 1 then fake.close_requested() end
  if updates == 5 then game.event.quit() end
end
game.quit = function() quits = quits + 1; return quits == 1 end
game.run()
assert(quits == 1 and updates == 5, quits .. ' ' .. updates)
reset()
quits = 0
game.update = function() fake.close_requested() end
game.quit = function() quits = quits + 1 end
game.run()
assert(quits == 1)
-- No quit callback: the close request ends it.
reset()
game.update = function() fake.close_requested() end
game.run()

-- An error in update: game.run raises it with a traceback, the game was closed.
reset()
game.update = function() error('boom in update') end
local err = raises('boom in update', game.run)
assert(err:find('stack traceback', 1, true))
assert(fake.closes() == 1)
-- ... and the same in load, draw and an event callback.
reset()
game.load = function() error('boom in load') end
game.update = function() error('update must not run') end
raises('boom in load', game.run)
assert(fake.closes() == 1)
reset()
game.draw = function() error('boom in draw') end
raises('boom in draw', game.run)
reset()
game.update = function() fake.key(0x04, true) end
game.keypressed = function() error('boom in keypressed') end
raises('boom in keypressed', game.run)
reset()
game.conf = function() error('boom in conf') end
raises('boom in conf', game.run)
assert(fake.opens() == 0)

-- The library is usable after an error.
reset()
game.update = function() game.event.quit() end
game.run()

-- Window functions: not running: nil and a message; running: true.
local ok, msg = game.window.setFullscreen(true)
assert(ok == nil and msg == 'no game is running')
assert(game.window.getFullscreen() == false)
reset()
game.update = function()
  assert(game.window.setFullscreen(false) == true)   -- already in a window
  assert(game.window.getFullscreen() == false)
  game.event.quit()
end
game.run()
print('loop ok')
