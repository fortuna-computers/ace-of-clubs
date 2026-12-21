-- bt.lua: wait for a condition in a board test, instead of a fixed sleep (16.65d).
--   lua /sd/tests/bt.lua [-t SECONDS] COMMAND ARGS...
-- Commands:
--   wm-start                  start /sys/wm/wm (stderr to wm.log, pid to wm.pid); wait for /mq/wm
--   wm-stop                   kill the pid in wm.pid; wait until /mq/wm is gone
--   spawn NAME PROG [ARGS...] start PROG: stdout to NAME.out, stderr to NAME.err, pid to NAME.pid
--   wait-window TITLE         until `wm list` has a line ending with "TITLE"; prints that listing
--   wait-window-prefix TEXT   like wait-window, for a title that starts with TEXT and goes on
--   wait-no-window TITLE      until it has none (wait-no-window-prefix TEXT: likewise by prefix)
--   wait-file PATH [TEXT]     until PATH exists (and contains TEXT)
--   wait-exit NAME            until the pid in NAME.pid is no longer a process
--   stop NAME                 kill the pid in NAME.pid, then wait-exit
--   wait-port PORT            until a TCP connect to 127.0.0.1:PORT works (not for one-shot servers)
-- State files are in the current directory. Exit 0 on success, 1 on a timeout or failure,
-- 2 on a usage error. Messages go to stdout (sh has no 2>, and the transcript must see them).
-- Polls every 100 ms; the default timeout is 10 s.
local posix = require "posix"
local ace = require "ace"

local USAGE = [[
usage: lua bt.lua [-t SECONDS] COMMAND ARGS...
  wm-start | wm-stop
  spawn NAME PROG [ARGS...] | stop NAME | wait-exit NAME
  wait-window TITLE | wait-window-prefix TEXT | wait-no-window TITLE
  wait-file PATH [TEXT] | wait-port PORT]]

local timeout = 10

local function usage()
  print(USAGE)
  os.exit(2)
end

local function fail(msg)
  print("bt: " .. msg)
  os.exit(1)
end

local function now()
  local s, ns = posix.clock_gettime()
  return s + ns / 1e9
end

-- Polls `check` (returns a truthy value when ready) until it is, or the timeout runs out.
-- Returns what `check` returned; on a timeout, prints what was waited for and exits 1.
local function wait_for(what, check)
  local deadline = now() + timeout
  while true do
    local r = check()
    if r then return r end
    if now() >= deadline then
      fail(string.format("timed out after %g s waiting for %s", timeout, what))
    end
    posix.sleep(0.1)
  end
end

local function exists(path) return posix.stat(path) ~= nil end

local function read_pid(name)
  local f = io.open(name .. ".pid")
  if not f then fail("no " .. name .. ".pid (was " .. name .. " started?)") end
  local pid = tonumber(f:read("a"))
  f:close()
  if not pid then fail(name .. ".pid holds no pid") end
  return pid
end

local function running(pid)
  for _, p in ipairs(ace.ps()) do
    if p.pid == pid and p.state == "running" then return true end
  end
  return false
end

-- Starts argv with stdout and stderr in files; the pid goes to NAME.pid. Not waited for.
local function start(name, argv, out_path, err_path)
  local opts = {}
  local out, err
  if out_path then out = assert(posix.open(out_path, "w")); opts.stdout = out end
  if err_path then err = assert(posix.open(err_path, "w")); opts.stderr = err end
  local pid, msg = posix.spawn(argv, opts)
  if out then out:close() end
  if err then err:close() end
  if not pid then fail("can't start " .. argv[1] .. ": " .. tostring(msg)) end
  local f = assert(io.open(name .. ".pid", "w"))
  f:write(pid)
  f:close()
end

local function stop(name)
  local pid = read_pid(name)
  posix.kill(pid, 15)
  wait_for("process " .. name .. " (pid " .. pid .. ") to end", function() return not running(pid) end)
end

-- The output of `wm list`, whole ("" if it can't run).
local function wm_list()
  local r, w = posix.pipe()
  local pid = posix.spawn({ "/sys/wm/wm", "list" }, { stdout = w })
  w:close()
  if not pid then r:close() return "" end
  local parts = {}
  repeat
    local chunk = r:read()
    parts[#parts + 1] = chunk
  until chunk == ""
  r:close()
  posix.wait(pid)
  return table.concat(parts)
end

local function has_window(list, title)
  local suffix = '"' .. title .. '"'
  for line in list:gmatch("[^\n]+") do
    local text = line:gsub("%s+$", "")
    if #text >= #suffix and text:sub(-#suffix) == suffix then return true end
  end
  return false
end

-- A line whose quoted title starts with `prefix` (the title's tail is not known to the test).
local function has_window_prefix(list, prefix)
  local needle = '"' .. prefix
  for line in list:gmatch("[^\n]+") do
    local text = line:gsub("%s+$", "")
    local at = text:find(needle, 1, true)
    if at and text:sub(-1) == '"' and at < #text then return true end
  end
  return false
end

local commands = {}

function commands.wm_start(a)
  if #a ~= 0 then usage() end
  start("wm", { "/sys/wm/wm" }, nil, "wm.log")
  wait_for("the window manager (/mq/wm)", function() return exists("/mq/wm") end)
end

function commands.wm_stop(a)
  if #a ~= 0 then usage() end
  posix.kill(read_pid("wm"), 15)
  wait_for("the window manager to go (/mq/wm)", function() return not exists("/mq/wm") end)
end

function commands.spawn(a)
  if #a < 2 then usage() end
  local name = table.remove(a, 1)
  start(name, a, name .. ".out", name .. ".err")
end

function commands.wait_window(a)
  if #a ~= 1 then usage() end
  local list = wait_for('window "' .. a[1] .. '"', function()
    local l = wm_list()
    return has_window(l, a[1]) and l
  end)
  io.write(list)
end

function commands.wait_window_prefix(a)
  if #a ~= 1 then usage() end
  local list = wait_for('window "' .. a[1] .. '..."', function()
    local l = wm_list()
    return has_window_prefix(l, a[1]) and l
  end)
  io.write(list)
end

function commands.wait_no_window(a)
  if #a ~= 1 then usage() end
  wait_for('window "' .. a[1] .. '" to close', function() return not has_window(wm_list(), a[1]) end)
end

function commands.wait_no_window_prefix(a)
  if #a ~= 1 then usage() end
  wait_for('window "' .. a[1] .. '..." to close', function() return not has_window_prefix(wm_list(), a[1]) end)
end

function commands.wait_file(a)
  if #a < 1 or #a > 2 then usage() end
  local path, text = a[1], a[2]
  wait_for(text and ("text '" .. text .. "' in " .. path) or ("file " .. path), function()
    if not exists(path) then return false end
    if not text then return true end
    local f = io.open(path)
    if not f then return false end
    local data = f:read("a")
    f:close()
    return data:find(text, 1, true) ~= nil
  end)
end

function commands.wait_exit(a)
  if #a ~= 1 then usage() end
  local pid = read_pid(a[1])
  wait_for("process " .. a[1] .. " (pid " .. pid .. ") to end", function() return not running(pid) end)
end

function commands.stop(a)
  if #a ~= 1 then usage() end
  stop(a[1])
end

function commands.wait_port(a)
  if #a ~= 1 or not tonumber(a[1]) then usage() end
  local socket = require "socket"
  local port = tonumber(a[1])
  wait_for("TCP port " .. port, function()
    local c = socket.tcp()
    c:settimeout(1)
    local ok = c:connect("127.0.0.1", port)
    c:close()
    return ok
  end)
end

local args = { table.unpack(arg) }
if args[1] == "-t" then
  timeout = tonumber(args[2])
  if not timeout or timeout <= 0 then usage() end
  table.remove(args, 1)
  table.remove(args, 1)
end
local cmd = table.remove(args, 1)
if not cmd then usage() end
local fn = commands[cmd:gsub("-", "_")]
if not fn then usage() end
fn(args)
