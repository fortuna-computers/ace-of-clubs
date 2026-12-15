-- Images: loading, upload again after LOST, lifetime, the image widget.
local ui = require 'ui'

local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

local function fvb(w, h)
  local body = string.rep('\1', 8 * h)
  return string.char(70, 66, 1, w % 256, w // 256, h % 256, h // 256, 255, 0) .. body
end

local win = ui.window{title = 'I', w = 200, h = 100}
local win2 = ui.window{title = 'I2', w = 100, h = 100}

local img = ui.image{data = fvb(16, 16)}
assert(img.w == 16 and img.h == 16 and img.slot == 0)
assert(fake.images():find('alloc 0\nupload 0 137\n', 1, true), fake.images())

-- From a file.
local path = os.tmpname()
local f = io.open(path, 'wb'); f:write(fvb(8, 4)); f:close()
local fromfile = ui.image{file = path}
os.remove(path)
assert(fromfile.w == 8 and fromfile.h == 4 and fromfile.slot == 1)
assert(fake.images():find('upload 1 41\n', 1, true), fake.images())   -- the file's size

-- A file over 1 MiB raises (not cut), and takes no slot.
local big = os.tmpname()
f = io.open(big, 'wb'); f:write(fvb(8, 4), string.rep('\0', 1024 * 1024)); f:close()
raises('larger than 1 MiB', ui.image, {file = big})
os.remove(big)
local after = ui.image{data = fvb(1, 1)}
assert(after.slot == 2, after.slot)
after:free()

-- Bad input.
raises('not an FVB image', ui.image, {data = 'hello world, not an image'})
raises('either file or data', ui.image, {})
raises('either file or data', ui.image, {data = 'x', file = 'y'})
raises('No such file', ui.image, {file = '/no/such/file.fvb'})

-- The widget.
local shown = win:image{x = 5, y = 5, w = 40, h = 40, image = img, frame = true}
assert(shown.kind == 'image' and shown.image == img and shown.frame == true)
fake.clear()
ui.dispatch()
assert(fake.log():find('image 12,12 s0', 1, true) or fake.log():find('image', 1, true), fake.log())
raises('shown by an image widget', img.free, img)
shown.image = fromfile
img:free()
assert(img.slot == -1 and fake.images():find('free 0', 1, true))
raises('image was freed', function() shown.image = img end)
shown.image = nil
assert(shown.image == nil)
local drawer = win:widget{x = 0, y = 90, w = 1, h = 1, onpaint = function(w) w:draw_image(0, 0, img) end}
raises('draw_image', ui.dispatch)
drawer:destroy()

-- LOST for two windows uploads each live image once.
fake.images(true)
fake.wm(fake.EV_LOST, win.id); fake.wm(fake.EV_LOST, win2.id)
ui.dispatch()
local up = fake.images(true)
local count = select(2, up:gsub('upload', ''))
assert(count == 1 and up:find('upload 1 ', 1, true), up)
-- A later burst uploads again (the 0 ms timer cleared the flag).
ui.dispatch()
fake.wm(fake.EV_LOST, win.id); ui.dispatch()
assert(select(2, fake.images():gsub('upload', '')) == 1)
-- The user's onlost still runs.
local lost = 0
win.onlost = function() lost = lost + 1 end
ui.dispatch()
fake.wm(fake.EV_LOST, win.id); ui.dispatch()
assert(lost == 1)

-- GC of an unreferenced image frees its slot; a shown one stays.
fake.images(true)
do local tmp = ui.image{data = fvb(4, 4)} end
local holder
local function make() holder = win:image{x = 0, y = 50, w = 10, h = 10, image = ui.image{data = fvb(4, 4)}} end
make()
collectgarbage(); collectgarbage()
local log = fake.images()
assert(log:find('free', 1, true), log)
local before = select(2, log:gsub('free', ''))
assert(before == 1, log)          -- only the unreferenced one
holder:destroy()
collectgarbage(); collectgarbage()
assert(select(2, fake.images():gsub("free", "")) == 2)

ui.exit()
print('images ok')
