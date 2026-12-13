-- Menu bar and popup menus: encoding, ids mapped back, bad items.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

local win = ui.window{title = 'M', w = 200, h = 100}
local W = win.id
local picked = {}
win.onmenu = function(w, id) picked[#picked + 1] = id end

local menu = {
  {'File', {'Open...', id = 'open', key = 'Ctrl+O'}, '-', {'Quit', id = 'quit', disabled = true}},
  {'View', {'Grid', checked = true, id = 42}, {'Zoom', {'In', id = 'zin'}, {'Out', id = 'zout'}}, 'Plain'},
}
win.menu = menu
-- title, 3 items, title, 2 + 2 (submenu) + parent + 1 = 1+3+1+2+2... counted by the fake:
-- File, Open, -, Quit, View, Grid, Zoom, In, Out, Plain = 10
assert(fake.count('menu 1 10') == 1, fake.log())
assert(win.menu == menu)

-- C ids: 1.. in order of the pickable items (Open=1, Quit=2, Grid=3, In=4, Out=5, Plain=6).
fake.menu(W, 1); fake.menu(W, 3); fake.menu(W, 5); fake.menu(W, 6)
ui.dispatch()
assert(picked[1] == 'open' and picked[2] == 42 and picked[3] == 'zout' and picked[4] == 'Plain',
       table.concat({tostring(picked[1]), tostring(picked[2]), tostring(picked[3]), tostring(picked[4])}, ','))
fake.menu(W, 99); ui.dispatch()
assert(picked[5] == 99)   -- unknown ids come back as numbers

win.menu = nil
assert(win.menu == nil)
assert(fake.count('menu 1 0') == 1)

-- Popup menus, on a widget: one level lower.
local lbl = win:label{x = 0, y = 0, w = 50, h = 20, text = 'p'}
local seen, closed = {}, 0
lbl.onmenu = function(w, id) seen[#seen + 1] = id end
lbl.onmenuclosed = function() closed = closed + 1 end
fake.clear()
lbl:popup_menu(10, 20, {
  {'Cut', id = 'cut', key = 'Ctrl+X'}, '-', {'Paste', id = 'paste', disabled = true},
  {'More', {'Deeper', id = 'deep'}},
})
local log = fake.log()
assert(log:find('menu popup 1 10,20 5', 1, true), log)
assert(log:find('menu item 1000 f0x0 "Cut"', 1, true), log)
assert(log:find('f0x1 ""', 1, true), log)                    -- the separator
assert(log:find('menu item 1001 f0x2 "Paste"', 1, true), log)
assert(log:find('"Deeper"', 1, true))
fake.popup_done(W, true, 1001 - 1000 + 1000)  -- picks "Paste" (1001)
ui.dispatch()
assert(seen[1] == 'paste' and closed == 1, tostring(seen[1]) .. closed)
-- A dismissed popup: closed only.
lbl:popup_menu(0, 0, {'Only'})
fake.popup_done(W, false)
ui.dispatch()
assert(#seen == 1 and closed == 2)

-- Bad items raise.
raises('bad shortcut key', function() win.menu = {{'T', {'x', key = 'Ctrl+Nope'}}} end)
raises('string or a table', function() win.menu = {{'T', 5}} end)
raises('starts with its title', function() win.menu = {{5}} end)
raises('label', function() win.menu = {{'T', {id = 'x'}}} end)
raises('nest at most', function() win.menu = {{'T', {'a', {'b', {'c', {'d'}}}}}} end)
raises('bar entry is a table', function() win.menu = {'File'} end)
raises('table expected', function() lbl:popup_menu(0, 0, 'x') end)
raises('longer than', function() win.menu = {{'T', string.rep('x', 60)}} end)

-- Keys: names are case-insensitive; a plain character; modifiers combine.
win.menu = {{'K', {'a', key = 'ctrl+shift+F5'}, {'b', key = 'Alt+x'}, {'c', key = 'Super+Enter'},
              {'d', key = 'PgUp'}, {'e', key = 'Ctrl++'}}}
assert(fake.count('menu 1 6') == 1, fake.log())
assert(ui.color('face') >= 0 and ui.color('text') >= 0)
raises('unknown value', ui.color, 'nope')

ui.exit()
print('menus ok')
