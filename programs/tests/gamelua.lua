-- gamelua.lua: the Lua binding of the game library (task 9.17g1) against the real
-- window manager: it starts /sys/wm/wm itself. Needs the graphics card.
-- Run: lua /sys/tests/gamelua.lua      Prints failures and a summary.
-- The behavior is host-tested (programs/lualib/game.so/test/); this checks the
-- module loads on the board and a game runs in a window, draws an image and
-- switches to full screen and back.
local passed, failed = 0, 0
local function check(ok, what)
  if ok then passed = passed + 1
  else failed = failed + 1; print("FAIL: " .. what) end
end

local posix = require "posix"
local log = posix.open("gamelua.log", "w")
local wm = posix.spawn({ "/sys/wm/wm" }, { stdout = log, stderr = log })
check(wm ~= nil, "start the window manager")

local ok, game = pcall(require, "game")
check(ok, "require 'game': " .. tostring(game))
if not ok then os.exit(1) end

local function log_has(text)
  local f = io.open("gamelua.log")
  if not f then return false end
  local all = f:read("a")
  f:close()
  return all:find(text, 1, true) ~= nil
end
local up = false
for _ = 1, 100 do
  if log_has("wm: running") then up = true; break end
  posix.sleep(0.1)
end
check(up, "the window manager is running")

if up then
  -- An FVB in the current directory: 16x16, format 0 (4 bits a pixel), no transparent color.
  local path = "gamelua.fvb"
  local f = assert(io.open(path, "wb"))
  f:write("FB\1\16\0\16\0\0\0", string.rep("\x52\x25", 8 * 16 // 2))
  f:close()

  local updates, draws, loaded, conf_seen = 0, 0, false, false
  local keys, fs_on, fs_off, fs_msg = 0, nil, nil, nil
  local img, quad
  local t_start
  game.conf = function(t) conf_seen = t.title == "gamelua" or t.title == "game"; t.fps = 60 end
  game.load = function()
    loaded = true
    img = game.graphics.newImage(path)
    quad = game.graphics.newQuad(0, 0, 8, 8)
    t_start = game.timer.getTime()
    -- game.audio: a tune plays (the card may have no audio: then the calls fail with a message)
    local A = game.audio
    local okt, tune = pcall(A.newTune, "t120 o4 cdefgab")
    check(okt, "newTune: " .. tostring(tune))
    check(not pcall(A.newTune, "o9c"), "a bad tune raises")
    check(not pcall(A.newSource, "/nonexistent.wav", "static"), "a missing sample raises")
    if okt then
      local p, perr = tune:play()
      check(p == true and tune:isPlaying(), "a tune plays: " .. tostring(perr))
      tune:stop()
      check(not tune:isPlaying(), "a stopped tune is not playing")
    end
    local b, berr = A.beep()
    check(b == true, "beep: " .. tostring(berr))
  end
  game.update = function(dt)
    updates = updates + 1
    local t = game.timer.getTime() - t_start
    if updates == 30 then fs_on, fs_msg = game.window.setFullscreen(true) end
    if updates == 60 then fs_off = game.window.setFullscreen(false) end
    if t >= 1.5 then game.event.quit() end
  end
  game.draw = function()
    draws = draws + 1
    local g = game.graphics
    g.clear(1)
    g.setColor(4)
    g.rectangle("fill", 10, 10, 50, 30)
    g.setColor(15)
    g.circle("line", 100, 100, 20)
    g.print("gamelua", 8, 200)
    g.draw(img, 150, 20)
    g.draw(img, quad, 180, 20, { flipx = true })
  end
  game.keypressed = function() keys = keys + 1 end
  local ran, err = pcall(game.run)
  check(ran, "game.run: " .. tostring(err))
  check(conf_seen, "game.conf got the defaults")
  check(loaded, "game.load ran")
  check(updates >= 60 and updates <= 140, "update ran about 90 times: " .. updates)
  check(draws > 0, "draw ran: " .. draws)
  check(fs_on == true, "setFullscreen(true): " .. tostring(fs_on) .. " " .. tostring(fs_msg))
  check(fs_off == true, "setFullscreen(false): " .. tostring(fs_off))
  check(game.window.getFullscreen() == false, "windowed after the run")
  os.remove(path)
end
check(not log_has("out of sync") and not log_has("refused"), "the WM refused nothing")

if wm then posix.kill(wm); posix.wait(wm) end
log:close()
print(string.format("gamelua: %d passed, %d failed", passed, failed))
if failed > 0 then os.exit(1) else os.remove("gamelua.log") end
