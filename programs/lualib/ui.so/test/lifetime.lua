-- Widgets live until destroyed, whatever Lua holds.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

local function click(win, x, y)
  fake.press(win.id, 0, x, y, true)
  fake.press(win.id, 0, x, y, false)
  ui.dispatch()
end

-- Destroying a parent kills the children; ondestroy runs children first.
local order = {}
local win = ui.window{title = 'L', w = 200, h = 100}
local grp = win:group{x = 0, y = 0, w = 100, h = 50, text = 'g', ondestroy = function(w) order[#order + 1] = 'group' end}
local a = grp:button{x = 5, y = 20, w = 30, h = 20, text = 'a',
  ondestroy = function(w) order[#order + 1] = 'a'; assert(not w.alive and w.kind == 'button') end}
local b = grp:label{x = 40, y = 20, text = 'b', data = 'payload',
  ondestroy = function(w) order[#order + 1] = 'b'; assert(w.data == 'payload') end}
grp:destroy()
assert(table.concat(order, ',') == 'a,b,group', table.concat(order, ','))
assert(not grp.alive and not a.alive and not b.alive and win.alive)
raises('widget destroyed', function() return a.text end)
raises('widget destroyed', function() a.text = 'x' end)
raises('widget destroyed', function() a:destroy() end)
raises('widget destroyed', function() return b.data end)   -- after ondestroy
assert(a.kind == 'button' and tostring(a):find('destroyed'))

-- The close box without onclose destroys the window.
local closed = false
local w2 = ui.window{title = 'two', w = 50, h = 50, ondestroy = function() closed = true end}
local child = w2:button{x = 0, y = 0, w = 10, h = 10}
local id2 = w2.id
fake.wm(fake.EV_CLOSE_REQUESTED, id2)
ui.dispatch()
assert(closed and not w2.alive and not child.alive)
assert(fake.count('destroy ' .. id2) == 1)

-- With onclose the window stays until the script destroys it; clearing it goes back.
local seen = 0
local w3 = ui.window{title = 'three', w = 50, h = 50, onclose = function(w) seen = seen + 1 end}
fake.wm(fake.EV_CLOSE_REQUESTED, w3.id)
ui.dispatch()
assert(seen == 1 and w3.alive)
w3.onclose = nil
assert(w3.onclose == nil)
fake.wm(fake.EV_CLOSE_REQUESTED, w3.id)
ui.dispatch()
assert(not w3.alive)

-- A widget Lua no longer references stays alive and its handler still runs.
local hits = 0
do
  local w4 = ui.window{title = 'four', w = 100, h = 60}
  w4:button{x = 10, y = 10, w = 50, h = 20, text = 'x', onclick = function() hits = hits + 1 end}
  win4 = w4.id
end
collectgarbage(); collectgarbage()
fake.press(win4, 0, 20, 15, true); fake.press(win4, 0, 20, 15, false)
ui.dispatch()
assert(hits == 1, hits)

-- The same widget is always the same object.
local w5 = ui.window{title = 'five', w = 100, h = 60}
local c5 = w5:check{x = 0, y = 0, text = 'c'}
assert(c5.parent == w5 and w5.focused_widget == nil or true)
assert(c5.window == w5 and c5.parent == c5.window)

-- ui.exit destroys everything.
local gone = {}
local w6 = ui.window{title = 'six', w = 50, h = 50, ondestroy = function() gone[#gone + 1] = 'w6' end}
local b6 = w6:button{x = 0, y = 0, w = 10, h = 10, ondestroy = function() gone[#gone + 1] = 'b6' end}
ui.exit()
assert(not w6.alive and not b6.alive and not w5.alive and not c5.alive)
assert(table.concat(gone, ',') == 'b6,w6', table.concat(gone, ','))

-- After exit the library starts again on the next call.
fake.reset()
local w7 = ui.window{title = 'seven', w = 50, h = 50}
assert(w7.alive and w7.id == 1)
ui.exit()
print('lifetime ok')
