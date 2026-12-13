-- Fd watches: ui.watch on pipes, events, cancel, hang-up, closed fds, errors,
-- the dirty re-fire, targets, lifetime.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
  return err
end

local win = ui.window{title = 'Watch', w = 100, h = 60}

-- A pipe watched 'r': one call per dispatch while readable, none before.
local r, w = fake.pipe()
local calls = {}
local wa = ui.watch(r, 'r', function(watch, ev) calls[#calls + 1] = {watch, ev} end)
assert(wa.active and wa.target == r and wa.events == 'r')
ui.dispatch()
assert(#calls == 0)
fake.write(w, 'abc')
ui.dispatch()
assert(#calls == 1 and calls[1][1] == wa and calls[1][2] == 'r', tostring(calls[1] and calls[1][2]))
assert(fake.read(r) == 'abc')
ui.dispatch()
assert(#calls == 1)

-- cancel inside fn; a second cancel does nothing.
calls = {}
local wc = ui.watch(r, 'r', function(watch) calls[#calls + 1] = 1; watch:cancel(); watch:cancel() end)
wa:cancel()
assert(not wa.active)
fake.write(w, 'x')
ui.dispatch()
ui.dispatch()
assert(#calls == 1 and not wc.active)
wc:cancel()
assert(fake.read(r) == 'x')

-- 'w' on the write end fires; switching to 'r' stops it.
local n = 0
local ww = ui.watch(w, 'w', function(_, ev) assert(ev == 'w', ev); n = n + 1 end)
ui.dispatch()
assert(n == 1)
ww.events = 'r'
assert(ww.events == 'r' and ww.active)
ui.dispatch()
assert(n == 1)
ww.events = 'wr'
assert(ww.events == 'rw')
ww:cancel()
assert(ww.events == 'rw' and not ww.active)

-- Hang-up: with data left, 'rh' and the watch stays until drained; then 'h' ends it.
local evs = {}
local wh = ui.watch(r, 'r', function(_, ev)
  evs[#evs + 1] = ev
  if ev:find('r', 1, true) then fake.read(r) end
end)
fake.write(w, 'last')
fake.close(w)
ui.dispatch()
assert(evs[1] == 'rh', tostring(evs[1]))
assert(wh.active)
ui.dispatch()
assert(evs[2] == 'h', tostring(evs[2]))
assert(not wh.active)
ui.dispatch()
assert(#evs == 2)
fake.close(r)

-- Closing the watched fd without cancel: the loop raises, naming the fd.
r, w = fake.pipe()
local wn = ui.watch(r, 'r', function() end)
fake.close(r)
raises('ui.watch: fd ' .. r .. ' was closed while watched (cancel the watch first)', ui.dispatch)
assert(not wn.active)
ui.dispatch()   -- once only
fake.close(w)

-- An error in fn comes out of the loop.
r, w = fake.pipe()
local we = ui.watch(r, 'r', function() error('boom in watch') end)
fake.write(w, 'x')
local err = raises('boom in watch', ui.dispatch)
assert(tostring(err):find('stack traceback', 1, true))
we:cancel()

-- ... and out of a blocking message box's nested run, once.
local fired = 0
we = ui.watch(r, 'r', function() fired = fired + 1; error('boom in box') end)
raises('boom in box', ui.message_box, {owner = win, title = 'Q', text = 'x'})
assert(fired == 1, fired)
we:cancel()
fake.read(r)
ui.dispatch()

-- Dirty re-fire: a target with getfd and dirty (true twice, then false) gets
-- three calls from one write; without dirty, one.
local left = 2
local target = {getfd = function() return r end,
                dirty = function() left = left - 1; return left >= 0 end}
n = 0
local wd = ui.watch(target, 'r', function(watch, ev)
  assert(watch.target == target and ev == 'r', ev)
  n = n + 1
  if n == 1 then fake.read(r) end
end)
fake.write(w, 'x')
for _ = 1, 4 do ui.dispatch() end
assert(n == 3, n)
wd:cancel()
n = 0
wd = ui.watch({getfd = function() return r end}, 'r', function() n = n + 1; fake.read(r) end)
fake.write(w, 'x')
for _ = 1, 4 do ui.dispatch() end
assert(n == 1, n)
wd:cancel()

-- A dirty that raises is a handler error.
wd = ui.watch({getfd = function() return r end, dirty = function() error('dirty boom') end}, 'r',
  function() fake.read(r) end)
fake.write(w, 'x')
raises('dirty boom', ui.dispatch)
wd:cancel()

-- Targets, events and handlers that raise.
local nop = function() end
local wfl = ui.watch({getfd = function() return r + 0.0 end}, 'r', nop)   -- LuaSocket: a float
assert(wfl.active); wfl:cancel()
raises('returned a string, not an fd', ui.watch, {getfd = function() return 'x' end}, 'r', nop)
raises('returned -1 (closed?)', ui.watch, {getfd = function() return -1 end}, 'r', nop)
raises('the target must be an fd', ui.watch, 'abc', 'r', nop)
raises('the target must be an fd', ui.watch, {}, 'r', nop)
raises('fd -2 is not valid', ui.watch, -2, 'r', nop)
raises("bad events ''", ui.watch, r, '', nop)
raises("bad events 'x'", ui.watch, r, 'x', nop)
raises("bad events 'rr'", ui.watch, r, 'rr', nop)
raises('events must be a string', ui.watch, r, 1, nop)
raises('the handler must be a function', ui.watch, r, 'r', 'nop')
local wf = ui.watch(r, 'r', nop)
raises("bad events 'q'", function() wf.events = 'q' end)
raises("can't be set", function() wf.target = 3 end)
raises("no field 'foo'", function() return wf.foo end)
assert(tostring(wf):find('ui.watch (fd ' .. r, 1, true))
wf:cancel()

-- GC: the loop owns an active watch, whatever Lua holds.
n = 0
ui.watch(r, 'r', function(watch) n = n + 1; fake.read(r); watch:cancel() end)
collectgarbage(); collectgarbage()
fake.write(w, 'x')
ui.dispatch()
assert(n == 1, n)

-- ui.exit: every watch inactive, no call after reconnecting.
n = 0
local wx = ui.watch(r, 'r', function() n = n + 1 end)
ui.exit()
assert(not wx.active)
fake.write(w, 'x')
ui.init()
ui.dispatch()
assert(n == 0)
wx:cancel()

-- ui.run ends with the last window while watches are active.
local win2 = ui.window{title = 'Run', w = 50, h = 50}
local wr = ui.watch(w, 'w', function() win2:destroy() end)
ui.run()
assert(wr.active)
wr:cancel()
fake.close(r); fake.close(w)
print('watch ok')
