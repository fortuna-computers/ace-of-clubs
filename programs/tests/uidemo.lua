-- uidemo.lua: a small tour of the widget library for Lua (task 9.2.14b): a menu
-- bar, standard widgets with handlers, a canvas drawn by Lua (click to put dots,
-- arrow keys move a cursor), an image and a message box.
-- Run it from the Start menu (Demos), or: /sys/sh/lua /sys/tests/uidemo.lua
local ui = require "ui"

local win = ui.window{ title = "Lua widgets", w = 340, h = 240 }

win.menu = {
  { "File", { "Message...", id = "msg", key = "Ctrl+M" }, "-", { "Quit", id = "quit", key = "Ctrl+Q" } },
  { "Edit", { "Clear dots", id = "clear" } },
}

local status = win:label{ x = 8, y = 214, w = 320, h = 16, text = "Ready" }

-- Standard widgets.
local name = win:field{ x = 8, y = 8, w = 120, text = "Ada" }
local greet = win:button{ x = 134, y = 6, w = 80, h = 24, text = "Greet" }
local list = win:list{ x = 8, y = 40, w = 100, h = 70, items = { "Red", "Green", "Blue" }, selected = 1 }
local bar = win:progress{ x = 8, y = 118, w = 100, h = 14, show_text = true }
local check = win:check{ x = 8, y = 140, text = "Busy bar" }

greet.onclick = function() status.text = "Hello, " .. name.text .. "!" end
list.onchange = function(l) status.text = "Picked " .. l:text(l.selected) end
check.onchange = function(c) bar.busy = c.checked end
local ticks = ui.timer(200, function() if not check.checked then bar.value = (bar.value + 5) % 105 end end, true)

-- A canvas drawn by Lua.
local dots, cx, cy = {}, 50, 40
local canvas = win:widget{ x = 120, y = 40, w = 210, h = 120, focusable = true }
canvas.onpaint = function(w)
  w:draw_rect(0, 0, 210, 120, "field", true)
  for _, d in ipairs(dots) do w:draw_circle(d[1], d[2], 3, 3, true) end
  w:draw_line(cx - 5, cy, cx + 5, cy, "text")
  w:draw_line(cx, cy - 5, cx, cy + 5, "text")
  w:draw_bevel(0, 0, 210, 120, true)
  if w.focused then w:draw_focus(2, 2, 206, 116) end
end
canvas.onmousedown = function(w, m)
  w:focus()
  dots[#dots + 1] = { m.x, m.y }
  cx, cy = m.x, m.y
  w:invalidate()
  return true
end
canvas.onkeydown = function(w, k)
  local step = { left = { -4, 0 }, right = { 4, 0 }, up = { 0, -4 }, down = { 0, 4 } }
  local d = step[k.key]
  if d then
    cx, cy = math.max(0, math.min(209, cx + d[1])), math.max(0, math.min(119, cy + d[2]))
  elseif k.key == "space" then
    dots[#dots + 1] = { cx, cy }
  else
    return false
  end
  w:invalidate()
  return true
end

-- An image built in the script: concentric squares, as in the C demo.
local rows = {}
for y = 0, 15 do
  local row = {}
  for x = 0, 15, 2 do
    local function level(px) local dx = px < 8 and 7 - px or px - 8; local dy = y < 8 and 7 - y or y - 8; return (math.max(dx, dy) % 14) + 1 end
    row[#row + 1] = string.char(level(x) << 4 | level(x + 1))
  end
  rows[#rows + 1] = table.concat(row)
end
local img = ui.image{ data = "FB\1\16\0\16\0\255\0" .. table.concat(rows) }
win:image{ x = 120, y = 170, w = 20, h = 20, image = img, frame = true }
win:label{ x = 146, y = 174, text = "an image from a string" }

win.onmenu = function(w, id)
  if id == "quit" then ticks:cancel(); w:destroy()
  elseif id == "clear" then dots = {}; canvas:invalidate()
  elseif id == "msg" then
    local r = ui.message_box{ owner = w, title = "Question", text = "Do you like it?", buttons = "yesno", icon = "question" }
    status.text = "You said " .. tostring(r)
  end
end

ui.run()
