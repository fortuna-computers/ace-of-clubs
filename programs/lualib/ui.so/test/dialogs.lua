-- Dialogs, message and input boxes; timers and the clipboard.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

local win = ui.window{title = 'D', w = 300, h = 200}

-- Events pushed by a timer reach the loop only on a later pass, so a script of
-- steps runs on a repeating timer, one step per pass (the loop keeps waking).
local function script(...)
  local steps, n = {...}, 0
  local t
  t = ui.timer(1, function()
    n = n + 1
    if steps[n] then steps[n]() end
    if n >= #steps + 2 then t:cancel() end   -- two more passes to deliver the last event
  end, true)
end
local function focus(w) return function() fake.focus(w, true) end end
local function key(w, hid, ch) return function() fake.key(w, hid, ch or 0, 0, true) end end

script(focus(2), key(2, 0x28))   -- Enter: the default button
local r = ui.message_box{owner = win, title = 'Hi', text = 'Hello', buttons = 'yesno', icon = 'question'}
assert(r == 'yes', tostring(r))
assert(fake.count('owner 1 modal "Hi"') == 1, fake.log())

-- Esc: cancel, or no for yes/no.
script(focus(3), key(3, 0x29))
assert(ui.message_box{owner = win, title = 'Q', text = 'x', buttons = 'yesno'} == 'no')
script(focus(4), key(4, 0x29))
assert(ui.message_box{owner = win, title = 'Q', text = 'x', buttons = 'okcancel'} == 'cancel')

-- ondone: the box comes back at once and the handler runs later.
local done
local box = ui.message_box{owner = win, title = 'Async', text = 'x', ondone = function(b, res) done = {b, res} end}
assert(box.kind == 'dialog' and box.alive and done == nil)
fake.key(box.id, 0x28, 0, 0, true)
ui.dispatch()
assert(done and done[1] == box and done[2] == 'ok' and not box.alive)

-- Input box: the text, or nil, 'cancel'.
script(focus(6), key(6, 0x04, 97), key(6, 0x28))   -- 'a' over the selected initial text, then Enter
local text = ui.input_box{owner = win, title = 'Name', prompt = 'Your name', text = 'old'}
assert(text == 'a', tostring(text))
script(focus(7), key(7, 0x29))
local t2, why = ui.input_box{owner = win, title = 'Name', text = 'x'}
assert(t2 == nil and why == 'cancel', tostring(t2) .. tostring(why))
-- ondone(box, result, text)
local got
local ib = ui.input_box{owner = win, title = 'N', text = 'zz', ondone = function(b, res, txt) got = {res, txt} end}
fake.key(ib.id, 0x28, 0, 0, true)
ui.dispatch()
assert(got and got[1] == 'ok' and got[2] == 'zz', got and tostring(got[2]))

-- A dialog with widgets, closed from the script.
local dlg = ui.dialog{owner = win, title = 'Custom', w = 120, h = 60}
local ok = dlg:button{x = 10, y = 10, w = 40, h = 20, text = 'OK', onclick = function() dlg:close('ok') end}
local result
dlg.ondone = function(d, res) result = res end
assert(dlg.kind == 'dialog')
fake.press(dlg.id, 0, 15, 15, true); fake.press(dlg.id, 0, 15, 15, false)
ui.dispatch()
assert(result == 'ok' and not dlg.alive)

-- Blocking run, ended by a timer calling close with an integer result.
local d2 = ui.dialog{owner = win, title = 'Run', w = 50, h = 50}
script(function() d2:close(7) end)
assert(d2:run() == 7)
raises('is not valid', function()
  local d3 = ui.dialog{owner = win, title = 'x', w = 10, h = 10}
  d3:close(3)
end)

-- Owner destroyed: the dialog ends aborted, nil + 'canceled'.
local w2 = ui.window{title = 'Owner', w = 100, h = 100}
local d4 = ui.dialog{owner = w2, title = 'Child', w = 50, h = 50}
script(function() w2:destroy() end)
local res, reason = d4:run()
assert(res == nil and reason == 'canceled', tostring(res) .. tostring(reason))

-- Aborted with ondone: ondone(d, nil, 'canceled').
local w3 = ui.window{title = 'Owner3', w = 100, h = 100}
local ab
local d5 = ui.dialog{owner = w3, title = 'C', w = 50, h = 50, ondone = function(d, res, why) ab = {res, why} end}
w3:destroy()
assert(ab and ab[1] == nil and ab[2] == 'canceled')


-- Bad arguments.
raises("no property 'colour' in message_box", ui.message_box, {text = 'x', colour = 1})
raises('text is required', ui.message_box, {title = 'x'})
raises('unknown value', ui.message_box, {text = 'x', buttons = 'maybe'})
raises('default is', ui.message_box, {text = 'x', default = 5})
raises('owner must be a window', ui.message_box, {text = 'x', owner = win:button{w = 10, h = 10}})

-- Timers.
local fired = 0
local once = ui.timer(10, function(t) fired = fired + 1 end)
local rep = ui.timer(10, function(t) fired = fired + 100 end, true)
assert(once:active() and rep:active())
fake.advance(10); ui.dispatch()
assert(fired == 101, fired)
assert(not once:active() and rep:active())
fake.advance(10); ui.dispatch()
assert(fired == 201)
assert(rep:cancel() == true and rep:cancel() == false)
fake.advance(50); ui.dispatch()
assert(fired == 201)
local later = ui.timer(100, function() end)
assert(ui.next_timeout() <= 100)
later:cancel()

-- Clipboard round trip, and through the library.
ui.set_clipboard('hello ✓')
assert(fake.clip() == 'hello ✓' and ui.clipboard() == 'hello ✓')
ui.set_clipboard('')
assert(ui.clipboard() == '')

-- ui.run ends with the last window.
for _, w in ipairs{win} do w:destroy() end
ui.run()
ui.exit()
print('dialogs ok')
