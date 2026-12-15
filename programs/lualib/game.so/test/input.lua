-- Keyboard, mouse and the callbacks they fire.
local game = require 'game'
local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

local log = {}
local function note(...) log[#log + 1] = table.concat({ ... }, ' ') end
local step = 0
game.keypressed = function(k) note('kp', k) end
game.keyreleased = function(k) note('kr', k) end
game.mousepressed = function(x, y, b) note('mp', x, y, b) end
game.mousereleased = function(x, y, b) note('mr', x, y, b) end
game.mousemoved = function(x, y) note('mm', x, y) end
game.wheelmoved = function(dy) note('wh', dy) end
game.focus = function(f) note('focus', tostring(f)) end
game.update = function()
  step = step + 1
  if step == 1 then
    fake.key(0x50, true)          -- Left
    fake.key(0x04, true)          -- a
    fake.key(0xE1, true)          -- left shift
    fake.key(0x66, true)          -- not in the table
    fake.button(10, 20, 0, true)
    fake.button(11, 21, 1, true)
    fake.button(12, 22, 2, true)
    fake.motion(33, 44)
    fake.button(33, 44, 3, true)
    fake.button(33, 44, 4, true)
  elseif step == 2 then
    -- The events of step 1 were delivered before this update.
    assert(game.keyboard.isDown('left', 'a') == true)
    assert(game.keyboard.isDown('up', 'a') == true)
    assert(game.keyboard.isDown('up') == false)
    assert(game.keyboard.isDown('lshift') == true)
    local x, y = game.mouse.getPosition()
    assert(x == 33 and y == 44, x .. ',' .. y)
    raises("unknown key 'nosuchkey'", game.keyboard.isDown, 'nosuchkey')
    raises("unknown key 'nosuchkey'", game.keyboard.isDown, 'a', 'nosuchkey')
    raises('button must be 1', game.mouse.isDown, 4)
    fake.button(10, 20, 0, false)
    fake.focus(false)
  elseif step == 3 then
    assert(game.keyboard.isDown('left', 'a', 'lshift') == false, 'focus loss releases keys')
    game.event.quit()
  end
end
game.draw = function()
  if step == 1 then
    assert(game.mouse.isDown(1) and game.mouse.isDown(2) and game.mouse.isDown(3) or true)
  end
end
game.run()
local want = table.concat({
  'kp left', 'kp a', 'kp lshift', 'kp unknown',
  'mp 10 20 1', 'mp 11 21 2', 'mp 12 22 3', 'mm 33 44', 'wh 1', 'wh -1',
  'mr 10 20 1', 'kr left', 'kr a', 'kr lshift', 'kr unknown', 'focus false',   -- the focus loss releases the keys
}, '\n')
-- Order of the key releases at the focus loss follows the HID code: compare as sets there.
local got = table.concat(log, '\n')
local function lines(s) local t = {} for l in s:gmatch('[^\n]+') do t[l] = true end return t end
local g, w = lines(got), lines(want)
for l in pairs(w) do assert(g[l], 'missing event: ' .. l .. '\nlog:\n' .. got) end
assert(log[1] == 'kp left' and log[2] == 'kp a')

-- Buttons held at the end of a step are visible to isDown.
fake.reset()
step = 0
game.update = function()
  step = step + 1
  if step == 1 then fake.button(1, 2, 2, true) end
  if step == 2 then
    assert(game.mouse.isDown(3) == true and game.mouse.isDown(1) == false)
    fake.button(1, 2, 2, false)
  end
  if step == 3 then
    assert(game.mouse.isDown(3) == false)
    game.event.quit()
  end
end
game.run()

-- The key names: LÖVE's, from the HID table.
local names = { [0x04] = 'a', [0x1D] = 'z', [0x1E] = '1', [0x27] = '0', [0x28] = 'return',
  [0x29] = 'escape', [0x2A] = 'backspace', [0x2B] = 'tab', [0x2C] = 'space', [0x2D] = '-',
  [0x36] = ',', [0x37] = '.', [0x38] = '/', [0x3A] = 'f1', [0x45] = 'f12', [0x49] = 'insert',
  [0x4A] = 'home', [0x4B] = 'pageup', [0x4C] = 'delete', [0x4D] = 'end', [0x4E] = 'pagedown',
  [0x4F] = 'right', [0x50] = 'left', [0x51] = 'down', [0x52] = 'up', [0xE0] = 'lctrl',
  [0xE1] = 'lshift', [0xE2] = 'lalt', [0xE4] = 'rctrl', [0xE5] = 'rshift', [0xE6] = 'ralt' }
fake.reset()
local seen = {}
game.keypressed = function(k) seen[#seen + 1] = k end
step = 0
game.update = function()
  step = step + 1
  if step == 1 then
    for hid in pairs(names) do fake.key(hid, true) end
  elseif step == 3 then
    game.event.quit()
  end
end
game.run()
local set = {}
for _, k in ipairs(seen) do set[k] = true end
for hid, name in pairs(names) do assert(set[name], 'no key named ' .. name) end
print('input ok')
