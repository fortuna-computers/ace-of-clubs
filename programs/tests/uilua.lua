-- uilua.lua: the Lua binding of the widget library (tasks 9.2.14a, 9.2.16) against the real
-- window manager: it starts /sys/wm/wm itself. Needs the graphics card.
-- Run: lua /sys/tests/uilua.lua      Prints failures and a summary.
local passed, failed = 0, 0
local function check(ok, what)
  if ok then passed = passed + 1
  else failed = failed + 1; print("FAIL: " .. what) end
end

local posix = require "posix"
local log = posix.open("uilua.log", "w")
local wm = posix.spawn({ "/sys/wm/wm" }, { stdout = log, stderr = log })
check(wm ~= nil, "start the window manager")

local ok, ui = pcall(require, "ui")
check(ok, "require 'ui': " .. tostring(ui))
if not ok then os.exit(1) end

-- ui.init succeeds once the WM runs.
local function log_has(text)
  local f = io.open("uilua.log")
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
local connected = up and pcall(ui.init)
check(connected, "ui.init")

local function pump(ms)
  for _ = 1, ms // 10 do ui.dispatch(); posix.sleep(0.01) end   -- not os.clock: it counts CPU time
end

if connected then
  local win = ui.window{ title = "uilua", w = 300, h = 200, resizable = true }
  check(win.alive and win.kind == "window", "window")
  local clicks = 0
  win:label{ x = 5, y = 5, text = "label", align = "center", w = 60, h = 14 }
  win:button{ x = 5, y = 25, w = 60, h = 20, text = "btn", onclick = function() clicks = clicks + 1 end }
  win:check{ x = 5, y = 50, text = "check", checked = true }
  win:radio{ x = 5, y = 70, text = "radio", selected = true }
  local fld = win:field{ x = 5, y = 90, w = 100, text = "field" }
  win:area{ x = 5, y = 115, w = 100, h = 40, text = "area" }
  win:scroll{ x = 130, y = 5, h = 80, max = 50, page = 5, value = 3 }
  local list = win:list{ x = 150, y = 5, w = 80, h = 60, items = { "a", "b", "c" }, selected = 2 }
  win:dropdown{ x = 150, y = 70, w = 80, items = { "x", "y" }, selected = 1 }
  win:group{ x = 150, y = 95, w = 100, h = 40, text = "group" }
  win:progress{ x = 5, y = 165, w = 100, h = 12, value = 40, show_text = true }
  check(list.selected == 2 and list:text(2) == "b" and fld.text == "field", "widget state")
  pump(300)

  win.menu = { { "File", { "Open", id = "open", key = "Ctrl+O" }, "-", { "Quit", id = "quit" } } }
  check(win.menu ~= nil, "menu bar")
  pump(200)
  local lbl = win:label{ x = 200, y = 150, text = "ctx", w = 40, h = 14 }
  lbl:popup_menu(0, 0, { { "Copy", id = "copy" }, { "Paste", id = "paste" } })
  pump(200)

  -- A custom widget painted, and an image from data shown in an image widget.
  local painted = 0
  local canvas = win:widget{ x = 200, y = 5, w = 60, h = 40, onpaint = function(w)
    painted = painted + 1
    w:draw_rect(0, 0, 60, 40, "field", true)
    w:draw_line(0, 0, 59, 39, "text")
    w:draw_circle(30, 20, 8, 3)
    w:draw_text(2, 2, "lua", "text")
    w:draw_bevel(0, 0, 60, 40, true)
  end }
  local fvb = "FB\1\8\0\8\0\255\0" .. string.rep("\17", 4 * 8)
  local img = ui.image{ data = fvb }
  local picture = win:image{ x = 200, y = 50, w = 20, h = 20, image = img, frame = true }
  check(img.w == 8 and img.h == 8 and picture.image == img, "image")
  pump(300)
  check(painted > 0, "custom widget painted")

  local fired = 0
  ui.timer(50, function() fired = fired + 1 end)
  local rep = ui.timer(30, function() fired = fired + 10 end, true)
  pump(400)
  rep:cancel()
  check(fired >= 11, "timers: " .. fired)

  ui.set_clipboard("uilua ✓")
  check(ui.clipboard() == "uilua ✓", "clipboard round trip")
  check(ui.color("face") >= 0, "theme color")

  local result
  local dlg = ui.dialog{ owner = win, title = "dlg", w = 120, h = 60 }
  ui.timer(200, function() dlg:close("ok") end)
  result = dlg:run()
  check(result == "ok", "dialog ended by a timer: " .. tostring(result))
  check(not dlg.alive, "dialog destroyed")

  -- Fd watches (9.2.16). A LuaSocket loopback connection: three lines in one
  -- send arrive as one readable event; LuaSocket buffers them, and the binding's
  -- dirty re-fire hands each to its own call.
  local function pump_until(cond, ms)
    for _ = 1, ms // 10 do
      if cond() then return true end
      ui.dispatch(); posix.sleep(0.01)
    end
    return cond()
  end
  local socket = require "socket"
  local server = assert(socket.bind("127.0.0.1", 0))
  local _, port = server:getsockname()
  server:settimeout(2)
  local client = assert(socket.connect("127.0.0.1", tonumber(port)))
  local peer = assert(server:accept())
  client:settimeout(0)
  local lines, sev, closed = {}, {}, false
  local wsock = ui.watch(client, "r", function(w, ev)
    sev[#sev + 1] = ev
    if not ev:find("r", 1, true) then return end   -- 'h'/'e' alone: auto-canceled
    local line, err = client:receive("*l")
    if line then lines[#lines + 1] = line
    elseif err == "closed" then closed = true; w:cancel() end
  end)
  check(wsock.target == client and wsock.events == "r", "socket watch fields")
  peer:send("one\ntwo\nthree\n")
  pump_until(function() return #lines == 3 end, 2000)
  check(#lines == 3 and lines[1] == "one" and lines[3] == "three",
        "socket watch got three lines: " .. table.concat(lines, ",") .. " events " .. table.concat(sev, ","))
  peer:close()
  pump_until(function() return not wsock.active end, 2000)
  check(not wsock.active, "socket watch ended after the close: events " .. table.concat(sev, ","))
  print("uilua: socket close events " .. table.concat(sev, ",") .. (closed and " (receive: closed)" or ""))
  client:close()

  -- A posix pipe, posix.fd objects as targets: closing the write end ends the watch.
  local pr, pw = posix.pipe()
  local got, pev = "", {}
  local wpipe = ui.watch(pr, "r", function(_, ev)
    pev[#pev + 1] = ev
    if ev:find("r", 1, true) then got = got .. pr:read() end
  end)
  pw:write("ping")
  pump_until(function() return got == "ping" end, 1000)
  pw:close()
  pump_until(function() return not wpipe.active end, 1000)
  check(got == "ping" and not wpipe.active, "pipe watch: got '" .. got .. "', events " .. table.concat(pev, ","))
  pr:close()

  -- ui.run ends with the last window, even with a watch active.
  local wlisten = ui.watch(server, "r", function() end)
  ui.timer(100, function() if win.alive then win:destroy() end end)
  ui.run()
  check(not win.alive, "ui.run ended with the last window")
  check(wlisten.active, "a watch stays active after ui.run")
  wlisten:cancel()
  server:close()
  ui.exit()
end
-- The WM's log shows nothing refused.
check(not log_has("out of sync") and not log_has("refused"), "the WM refused nothing")

if wm then posix.kill(wm); posix.wait(wm) end
log:close()
check(connected, "done")
print(string.format("uilua: %d passed, %d failed", passed, failed))
if failed > 0 then os.exit(1) else os.remove("uilua.log") end
