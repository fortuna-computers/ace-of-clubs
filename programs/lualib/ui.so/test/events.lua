-- Events reach the handlers; selections; handler removal.
local ui = require 'ui'

local win = ui.window{title = 'E', w = 300, h = 200, resizable = true}
local W = win.id

local function click(x, y, button)
  fake.press(W, button or 0, x, y, true)
  fake.press(W, button or 0, x, y, false)
  ui.dispatch()
end

-- Button click: the handler gets the widget first.
local got = {}
local btn = win:button{x = 10, y = 10, w = 80, h = 24, text = 'Go', onclick = function(w) got[#got + 1] = w end}
click(20, 20)
assert(#got == 1 and got[1] == btn)
btn.onclick = function(w) got[#got + 1] = 'second' end
click(20, 20)
assert(got[2] == 'second')
btn.onclick = nil
click(20, 20)
assert(#got == 2)
btn.enabled = false
btn.onclick = function() got[#got + 1] = 'disabled' end
click(20, 20)
assert(#got == 2)

-- Check box: the user's toggle emits onchange, ours does not.
local changes = 0
local chk = win:check{x = 100, y = 10, text = 'c', onchange = function(w) changes = changes + 1 end}
click(105, 15)
assert(chk.checked == true and changes == 1)
chk.checked = false
assert(changes == 1)

-- Field: typing emits onchange, Enter onactivate.
local typed, activated = 0, 0
local fld = win:field{x = 10, y = 50, w = 120, onchange = function() typed = typed + 1 end,
                      onactivate = function() activated = activated + 1 end}
fld:focus()
fake.focus(W, true); ui.dispatch()
fake.key(W, 0x04, 97, 0, true); fake.key(W, 0x05, 98, 0, true); ui.dispatch()
assert(fld.text == 'ab' and typed == 2, tostring(fld.text) .. typed)
fake.key(W, 0x28, 0, 0, true); ui.dispatch()
assert(activated == 1)
-- Selection positions, 1-based inclusive; empty at the cursor.
local i, j = fld:selection()
assert(i == 3 and j == 2, i .. ',' .. j)
fld.text = 'héllo'   -- UTF-8: é is 2 bytes
fld:select(1, 3)      -- 'hé'
i, j = fld:selection()
assert(i == 1 and j == 3)
fld:select(1, 2)      -- inside a code point: moved back to a start
i, j = fld:selection()
assert(i == 1 and j <= 2, j)
fld:select(1, 100)    -- clamped
i, j = fld:selection()
assert(i == 1 and j == #'héllo', j)
assert(typed == 2)    -- our changes never emit

-- List: selection by the user, rows and values after insert and remove.
local picks = {}
local list = win:list{x = 150, y = 50, w = 100, h = 80, items = {'one', {'two', 22}, {'three', 33}},
                      onchange = function(w) picks[#picks + 1] = w.selected end}
click(160, 56)    -- first row
assert(list.selected == 1 and picks[#picks] == 1, tostring(picks[#picks]))
fake.key(W, 0x51, 0, 0, true); ui.dispatch()   -- Down
assert(list.selected == 2 and list:value(list.selected) == 22)
list:insert(2, 'new', 'v')
assert(list:value(3) == 22 and list:value(4) == 33 and list:value(2) == 'v')
list:remove(1)
assert(list:text(1) == 'new' and list:value(2) == 22)

-- Scroll: arrows change the value and emit.
local sv = {}
local sc = win:scroll{x = 270, y = 0, h = 100, max = 100, page = 10, onchange = function(w) sv[#sv + 1] = w.value end}
click(278, 92)   -- down arrow
assert(#sv == 1 and sc.value == 1, #sv)
sc.value = 50
assert(#sv == 1)

-- The window's own events.
local resized, focus, lost = {}, {}, 0
win.onresize = function(w, ww, hh) resized = {ww, hh} end
win.onfocus = function(w, on) focus[#focus + 1] = on end
win.onlost = function() lost = lost + 1 end
fake.geometry(W, 5, 5, 250, 150); ui.dispatch()
assert(resized[1] == 250 and resized[2] == 150 and win.w == 250)
fake.focus(W, false); ui.dispatch()
assert(focus[#focus] == false)
fake.wm(fake.EV_LOST, W); ui.dispatch()
assert(lost == 1)

-- Context menu event (right click on a widget with oncontext).
local ctx
local lbl = win:label{x = 10, y = 120, w = 100, h = 20, text = 'ctx', oncontext = function(w, c) ctx = c end}
click(20, 125, 1)
assert(ctx ~= nil and ctx.x == 10 and ctx.y == 5 and ctx.keyboard == false, ctx and ctx.x)

-- A coroutine that called ui functions and ended: later handlers run on the
-- main thread, not on the dead (collected) coroutine.
local co = coroutine.create(function()
  win:button{x = 130, y = 120, w = 80, h = 20, text = 'Co',
             onclick = function() got.co_main = select(2, coroutine.running()) end}
  ui.timer(100000, function() end):cancel()
end)
assert(coroutine.resume(co))
co = nil
collectgarbage(); collectgarbage()
click(140, 125)
assert(got.co_main == true)

ui.exit()
print('events ok')
