-- Errors: a handler's error comes out of the loop; C failures raise with the errno text.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
  return err
end

-- No window manager: the first call that needs it raises.
fake.fail_next_event(0)
-- (the fake always connects; the errno path is checked on the board)

local win = ui.window{title = 'Err', w = 100, h = 60}
local W = win.id
local btn = win:button{x = 0, y = 0, w = 50, h = 20, text = 'x',
  onclick = function() error('boom in handler') end}

-- A handler error stops dispatch and is re-raised, with the traceback.
fake.press(W, 0, 5, 5, true); fake.press(W, 0, 5, 5, false)
local err = raises('boom in handler', ui.dispatch)
assert(tostring(err):find('stack traceback', 1, true))
-- The library is usable afterwards.
btn.onclick = function() end
fake.press(W, 0, 5, 5, true); fake.press(W, 0, 5, 5, false)
ui.dispatch()

-- Only the first error of a dispatch is kept.
local t = {}
win:button{x = 60, y = 0, w = 30, h = 20, onclick = function() error('second') end}
btn.onclick = function() error('first') end
fake.press(W, 0, 5, 5, true); fake.press(W, 0, 5, 5, false)
fake.press(W, 0, 65, 5, true); fake.press(W, 0, 65, 5, false)
local e = raises('first', ui.dispatch)
assert(not tostring(e):find('second', 1, true))
ui.dispatch()   -- the second event had been dropped or runs now; either way no stale error
btn.onclick = nil

-- A non-string error value comes out as it is.
local timer = ui.timer(1, function() error({code = 7}) end)
fake.advance(5)
local ok, v = pcall(ui.dispatch)
assert(not ok and type(v) == 'table' and v.code == 7)

-- A timer handler error ends ui.run.
ui.timer(1, function() error('in timer') end)
fake.advance(5)
raises('in timer', ui.run)

-- Errors of C calls name the call and the errno text.
local area = win:area{x = 0, y = 30, w = 50, h = 20}
raises('ui: append: Invalid argument', area.append, area, string.char(0xff))   -- invalid UTF-8

-- Bad arguments.
raises('integer expected', ui.timer, 'soon', function() end)
raises('function expected', ui.timer, 10, 5)
raises('unknown value', function() win:label{align = 'diagonal'} end)

-- An error in a blocking box's nested run ends both runs and comes out once.
ui.timer(1, function() error('inside box') end)
fake.advance(5)
raises('inside box', ui.message_box, {owner = win, title = 'T', text = 'x'})
-- ... and the box is gone with its owner's dialogs list: new ones still work.
local again = ui.message_box{owner = win, title = 'T', text = 'y', ondone = function() end}
assert(again.alive)
again:close('ok')

ui.exit()
print('errors ok')
