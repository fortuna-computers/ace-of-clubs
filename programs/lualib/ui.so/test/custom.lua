-- Custom widgets: handlers, drawing, key bubbling.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

local win = ui.window{title = 'C', w = 200, h = 150}
local W = win.id
local seen = {}
local function note(s) seen[#seen + 1] = s end

local cw = win:widget{x = 10, y = 10, w = 100, h = 80, focusable = true,
  onpaint = function(w, r)
    note('paint ' .. r.x .. ',' .. r.y .. ' ' .. r.w .. 'x' .. r.h)
    w:draw_rect(0, 0, 100, 80, 'field', true)
    w:draw_rect(1, 1, 10, 10, 3)
    w:draw_line(0, 0, 99, 79, 'text')
    w:draw_circle(50, 40, 5, 7, true)
    w:draw_text(4, 4, 'hi', 'text', 'face')
    w:draw_bevel(0, 0, 100, 80, true)
    w:draw_focus(2, 2, 96, 76)
    w:clip(0, 0, 50, 50)
    assert(w:text_width('abc') == 3 * 7)
  end,
  onmousedown = function(w, m) note(('down %s %d,%d dbl=%s shift=%s'):format(m.button, m.x, m.y, tostring(m.double), tostring(m.mods.shift))); return true end,
  onmouseup = function(w, m) note('up ' .. tostring(m.inside)) end,
  onmousemove = function(w, m) note('move ' .. tostring(m.buttons.left)) end,
  onwheel = function(w, m) note('wheel ' .. m.wheel) return true end,
  onkeydown = function(w, k) note('keydown ' .. tostring(k.key) .. ' ' .. tostring(k.char)); return k.key == 'left' end,
  onchar = function(w, k) note('char ' .. k.char) end,
}
assert(cw.kind == 'widget' and cw.font_height > 0)
ui.dispatch()
local log = fake.log()
assert(seen[1] and seen[1]:find('paint 0,0 100x80', 1, true), seen[1])
assert(log:find('rect 10,10 100x80 c15 fill', 1, true), log)    -- 'field' role resolved
assert(log:find('rect 11,11 10x10 c3', 1, true))
assert(log:find('line 10,10 109,89 c0', 1, true))
assert(log:find('circle 60,50 r5 c7 fill', 1, true))
assert(log:find('text 14,14 f0 c0 bg15 "hi"', 1, true), log)
assert(log:find('clip 10,10 50x50', 1, true))

-- Mouse: fields.
seen = {}
fake.press(W, 0, 20, 20, true)
ui.dispatch()
assert(seen[#seen] == 'down left 10,10 dbl=false shift=false', seen[#seen])
fake.press(W, 0, 20, 20, false); ui.dispatch()
assert(seen[#seen] == 'up true')
seen = {}
fake.press_double(W, 0, 20, 20); ui.dispatch()
assert(seen[1]:find('dbl=true', 1, true), seen[1])
fake.press(W, 0, 20, 20, false); ui.dispatch()
fake.press(W, 0, 20, 20, true, 1); ui.dispatch()
assert(seen[#seen]:find('shift=true', 1, true), seen[#seen])
fake.press(W, 0, 20, 20, false); ui.dispatch()

-- Keys: unhandled bubble up, handled stop; char follows an unhandled key down.
cw:focus()
fake.focus(W, true); ui.dispatch()
seen = {}
fake.key(W, 0x50, 0, 0, true); ui.dispatch()      -- Left: handled
assert(#seen == 1 and seen[1] == 'keydown left nil', table.concat(seen, '|'))
seen = {}
fake.key(W, 0x04, 97, 0, true); ui.dispatch()     -- 'a': not handled, so char
assert(seen[1] == 'keydown a a' and seen[2] == 'char a', table.concat(seen, '|'))

-- A parent custom widget gets the keys the child leaves.
local outer = win:widget{x = 120, y = 10, w = 60, h = 60, onkeydown = function(w, k) note('outer ' .. k.key); return true end}
local inner = outer:widget{x = 0, y = 0, w = 20, h = 20, focusable = true, onkeydown = function() note('inner') end}
inner:focus(); ui.dispatch()
seen = {}
fake.key(W, 0x05, 98, 0, true); ui.dispatch()
assert(seen[1] == 'inner' and seen[2] == 'outer b', table.concat(seen, '|'))

-- Drawing outside onpaint raises; a bad color raises.
raises('draw_rect', cw.draw_rect, cw, 0, 0, 1, 1, 3)
local bad = win:widget{x = 0, y = 100, w = 10, h = 10, onpaint = function(w) w:draw_rect(0, 0, 5, 5, 99) end}
raises('not a palette index', ui.dispatch)
bad:destroy()
local bad2 = win:widget{x = 0, y = 100, w = 10, h = 10, onpaint = function(w) w:draw_rect(0, 0, 5, 5, 'nope') end}
raises("unknown color role 'nope'", ui.dispatch)
bad2:destroy()
ui.dispatch()

-- Library widgets take no low-level handlers.
local btn = win:button{x = 0, y = 120, w = 40, h = 20, text = 'b'}
raises("no property 'onpaint' in button", function() btn.onpaint = function() end end)

-- Built-in widgets still reach text and oncontext through the default proc.
cw.text = 'caption'
assert(cw.text == 'caption')

ui.exit()
print('custom ok')
