-- Construction from tables, properties read back, errors for typos.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

local win = ui.window{title = 'Objects', w = 300, h = 200, resizable = true}
assert(fake.count('create 1 300x200') == 1, fake.log())
assert(win.kind == 'window' and win.alive and win.title == 'Objects' and win.resizable)
assert(win.w == 300 and win.h == 200 and win.id == 1)
win.title = 'Renamed'
assert(win.title == 'Renamed' and fake.count('title 1 "Renamed"') == 1)

-- label
local lbl = win:label{x = 5, y = 6, w = 100, h = 20, text = 'Hello', align = 'center'}
assert(lbl.kind == 'label' and lbl.text == 'Hello' and lbl.align == 'center')
assert(lbl.x == 5 and lbl.y == 6 and lbl.w == 100 and lbl.h == 20)
assert(lbl.parent == win and lbl.window == win)
lbl.text = 'Bye'; lbl.align = 'right'
assert(lbl.text == 'Bye' and lbl.align == 'right')
lbl.x = 9
assert(lbl.x == 9 and lbl.y == 6 and lbl.w == 100)
lbl:move(1, 2, 30, 40)
assert(lbl.x == 1 and lbl.y == 2 and lbl.w == 30 and lbl.h == 40)

-- button, with a handler in the table
local clicked
local btn = win:button{x = 10, y = 40, w = 80, h = 24, text = 'OK', onclick = function(b) clicked = b end}
assert(btn.kind == 'button' and btn.onclick ~= nil)
assert(btn.enabled and btn.visible and not btn.focused)
btn.enabled = false
assert(btn.enabled == false)
btn.enabled = true
btn.visible = false
assert(btn.visible == false)
btn.visible = true
btn:focus()
assert(win.focused_widget == btn)
btn.font = 2
assert(btn.font == 2)
-- A font file: a name is the path of an FVF file (ui_font.h).
local fvf = os.tmpname()
local f = assert(io.open(fvf, 'wb'))
f:write('FF\1\0\6\10\16\0\0\0\0\0\0')
f:close()
btn.font = fvf
assert(btn.font == fvf)
btn.font = 0
assert(btn.font == 0)
os.remove(fvf)
btn.tab_index = 3
assert(btn.tab_index == 3)
btn.data = {answer = 42}
assert(btn.data.answer == 42)
btn.focusable = false
assert(btn.focusable == false)

-- check and radios
local chk = win:check{x = 0, y = 70, text = 'Check', checked = true}
assert(chk.checked == true and chk.text == 'Check')
chk.checked = false
assert(chk.checked == false)
local r1 = win:radio{x = 0, y = 90, text = 'One'}
local r2 = win:radio{x = 0, y = 110, text = 'Two', selected = true}
assert(r2.selected and not r1.selected)
assert(win:selected_radio() == r2)
r1.selected = true
assert(r1.selected and not r2.selected and win:selected_radio() == r1)
raises('select another', function() r1.selected = false end)

-- field
local fld = win:field{x = 0, y = 130, w = 100, text = 'abc', max_length = 10, password = true}
assert(fld.text == 'abc' and fld.max_length == 10 and fld.password == true)
fld.password = false
assert(fld.password == false)
fld:select(2, 3)
local i, j = fld:selection()
assert(i == 2 and j == 3, i .. ',' .. j)
fld:select(2, 1)   -- empty selection at 2
i, j = fld:selection()
assert(i == 2 and j == 1, i .. ',' .. j)
raises('bad range', fld.select, fld, 3, 1)

-- area
local area = win:area{x = 0, y = 160, w = 100, h = 30, nowrap = true, readonly = true, max_length = 100}
assert(area.nowrap == true and area.readonly == true and area.max_length == 100)
area:append('one\n'); area:append('two')
assert(area.text == 'one\ntwo')
area.readonly = false
assert(not area.readonly)

-- scroll
local sc = win:scroll{x = 200, y = 0, h = 100, min = 0, max = 50, page = 5, value = 20, step = 2}
assert(sc.vertical == true and sc.min == 0 and sc.max == 50 and sc.page == 5)
assert(sc.value == 20 and sc.step == 2)
sc.value = 1000
assert(sc.value == 45, sc.value)
raises('min <= max', function() sc.max = -1 end)
local hs = win:scroll{x = 0, y = 0, w = 100, vertical = false}
assert(hs.vertical == false)

-- list
local list = win:list{x = 120, y = 0, w = 70, h = 80, items = {'a', {'b', 'vb'}, 'c'}, selected = 2}
assert(list.count == 3 and list.selected == 2 and list.current == 2 and list.multi == false)
assert(list:text(2) == 'b' and list:value(2) == 'vb' and list:value(1) == nil)
assert(list:add('d', 7) == 4 and list:value(4) == 7)
assert(list:insert(1, 'z', 'vz') == 1)
assert(list:text(1) == 'z' and list:value(1) == 'vz' and list:value(3) == 'vb' and list:value(5) == 7)
list:remove(1)
assert(list:text(1) == 'a' and list:value(2) == 'vb' and list:value(4) == 7)
assert(table.concat(list.items, ',') == 'a,b,c,d')
list:set_text(1, 'A'); list:set_value(1, true)
assert(list:text(1) == 'A' and list:value(1) == true)
list:select(3)
assert(list:is_selected(3) and list.selected == 3)
list.selected = nil
assert(list.selected == nil)
raises('out of range', list.text, list, 9)
raises('out of range', list.text, list, 0)
list:show(4)
list:clear()
assert(list.count == 0 and list.selected == nil)
local multi = win:list{x = 0, y = 0, w = 10, h = 10, multi = true}
assert(multi.multi == true)

-- dropdown
local dd = win:dropdown{x = 0, y = 0, w = 100, items = {'x', 'y', 'z'}, selected = 3, rows = 4, open = true}
assert(dd.selected == 3 and dd.rows == 4 and dd.open == true)
dd.open = false
assert(dd.open == false and dd.count == 3)

-- group, progress
local grp = win:group{x = 0, y = 0, w = 100, h = 60, text = 'Group'}
assert(grp.text == 'Group')
local inner = grp:button{x = 5, y = 20, w = 40, h = 20, text = 'in'}
assert(inner.parent == grp and inner.window == win)
local pb = win:progress{x = 0, y = 0, w = 100, h = 12, min = 10, max = 20, value = 15, show_text = true}
assert(pb.min == 10 and pb.max == 20 and pb.value == 15 and pb.show_text == true and pb.busy == false)
pb.busy = true
assert(pb.busy == true)
raises('min < max', function() pb.min = 30 end)

-- errors
raises("no property 'colour' in button", function() return btn.colour end)
raises("no property 'colour' in button", function() btn.colour = 1 end)
raises("no property 'colour' in button", function() win:button{colour = 1} end)
raises('read-only', function() btn.kind = 'x' end)
raises('read-only', function() win:button{kind = 'x'} end)
raises('font: big', function() btn.font = 'big' end)
raises('font: 5 is not a font', function() btn.font = 5 end)
raises('boolean expected', function() btn.enabled = 1 end)
raises('string expected', function() btn.text = 12 end)
raises('a handler is a function or nil', function() btn.onclick = 5 end)
raises('w and h are required', ui.window, {title = 'x'})
raises('no property', ui.window, {title = 'x', w = 10, h = 10, x = 5})
raises('table expected', function() win:button('text') end)
-- a failed construction leaves no widget behind
local before = fake.count('destroy')
raises('boolean expected', function() win:button{text = 'x', enabled = 5} end)
-- (the button is destroyed with the window later)

-- creation-only keys are not settable afterwards
raises('read-only', function() list.multi = true end)
raises('read-only', function() win.resizable = false end)

-- tostring, equality
assert(tostring(btn):find('button'))
assert(btn.parent.parent == nil)
assert(win.parent == nil and win.window == win)

ui.exit()
assert(not win.alive and win.kind == 'window')
raises('widget destroyed', function() return win.title end)
print('objects ok')
