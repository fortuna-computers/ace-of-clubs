-- syscalls.lua: checks the posix and ace Lua modules (/sys/lualib). Works
-- in the current directory (must be writable: run it from /sd). Nothing
-- machine-wide is changed (no eject, format, mount, kshell, clock_settime).
-- Run: lua /sys/tests/syscalls.lua      Prints failures and a summary.
local passed, failed = 0, 0
local function check(ok, what)
  if ok then passed = passed + 1
  else failed = failed + 1; print("FAIL: " .. what) end
end

local posix = require "posix"
local ace = require "ace"
check(type(posix) == "table" and type(ace) == "table", "require")

-- Errors: nil, message, errno.
local r, msg, err = posix.stat("/no/such/file")
check(r == nil and msg:find("/no/such/file", 1, true) and math.type(err) == "integer",
      "stat of a missing file: " .. tostring(msg))

-- Directories and stat.
local dir = "syscalls.tmp"
posix.rmdir(dir .. "/sub"); os.remove(dir .. "/f"); posix.rmdir(dir)
local cwd = posix.getcwd()
check(type(cwd) == "string" and cwd:sub(1, 1) == "/", "getcwd: " .. tostring(cwd))
check(posix.mkdir(dir) == true, "mkdir")
check(posix.mkdir(dir) == nil, "mkdir of an existing dir fails")
check(posix.stat(dir).type == "dir", "stat of a dir")
check(posix.access(dir) == true and posix.access(dir .. "/none") == nil, "access")
check(posix.chdir(dir) == true, "chdir")
check(posix.getcwd() == cwd:gsub("/$", "") .. "/" .. dir, "getcwd after chdir: " .. tostring(posix.getcwd()))

-- File descriptors.
local f = posix.open("f", "w")
check(tostring(f):find("^posix.fd %(%d+%)$") ~= nil, "tostring: " .. tostring(f))
check(f:write("hello world") == 11, "write")
check(f:close() == true and tostring(f) == "posix.fd (closed)", "close")
check(not pcall(f.write, f, "x"), "write to a closed fd raises")
check(posix.stat("f").size == 11 and posix.stat("f").type == "file", "stat size")
do
  local g <close> = posix.open("f", "r+")
  check(g:read(5) == "hello", "read")
  check(g:seek("cur") == 5 and g:seek("end") == 11 and g:seek("set", 6) == 6, "seek")
  check(g:read() == "world" and g:read() == "", "read to end of file")
  check(g:stat().size == 11 and posix.fstat(g).size == 11, "fstat")
  check(g:truncate(5) == true and g:stat().size == 5, "truncate")
  check(math.type(g:fileno()) == "integer" and posix.read(g:fileno(), 2) == "", "fd as an integer")
end
check(not pcall(posix.open, "f", "q"), "bad mode raises")
check(posix.utime("f", 1000000000) == true and posix.stat("f").mtime // 2 == 500000000, "utime")
local names = posix.dir(".")
check(#names == 1 and names[1] == "f", "dir: " .. table.concat(names, ","))
check(posix.mkdir("sub") == true and #posix.dir() == 2, "dir with a subdirectory")
check(posix.rmdir("sub") == true, "rmdir")
check(os.remove("f") and posix.chdir("..") == true and posix.rmdir(dir) == true, "cleanup")

-- Pipes and processes.
local rd, wr = posix.pipe()
check(wr:write("through") == 7 and rd:read(100) == "through", "pipe")
wr:close(); rd:close()
check(math.type(posix.getpid()) == "integer" and posix.getpid() > 0, "getpid")
check(posix.setenv("SYSCALLS_T", "yes") == true and os.getenv("SYSCALLS_T") == "yes", "setenv")
check(posix.unsetenv("SYSCALLS_T") == true and os.getenv("SYSCALLS_T") == nil, "unsetenv")

rd, wr = posix.pipe()
local pid = posix.spawn({ "/sys/sh/echo", "from", "child" }, { stdout = wr })
check(math.type(pid) == "integer" and pid > 0, "spawn: " .. tostring(pid))
wr:close()
local got, code = posix.wait(pid)
check(got == pid and code == 0, "wait: " .. tostring(got) .. " " .. tostring(code))
check(rd:read() == "from child\n", "child's stdout into a pipe")
rd:close()
pid = posix.spawnp({ "false" })
got, code = posix.wait(pid)
check(got == pid and code == 1, "spawnp and an exit code")
check(posix.spawn({ "/sys/none" }) == nil, "spawn of a missing program")
pid = posix.spawn({ "/sys/sh/sleep", "5" })
check(posix.wait(pid, true) == 0, "wait with nohang")
check(posix.kill(pid) == true, "kill")
got, code = posix.wait(pid)
check(got == pid and code == 128 + 15, "killed exit code: " .. tostring(code))

-- Terminal (stdin is the terminal when run from sh).
if posix.isatty(0) then
  local t = posix.tcgetattr(0)
  check(type(t.icanon) == "boolean" and math.type(t.vmin) == "integer", "tcgetattr")
  check(posix.tcsetattr(0, { echo = false }) == true and posix.tcgetattr(0).echo == false, "tcsetattr")
  check(posix.tcsetattr(0, t) == true and posix.tcgetattr(0).echo == t.echo, "tcsetattr restore")
  local rows, cols = posix.winsize(0)
  check(rows > 0 and cols > 0, "winsize")
  check(posix.tcgetpgrp(0) > 0, "tcgetpgrp")
end

-- Time.
local s, ns = posix.clock_gettime()
check(math.abs(s - os.time()) <= 1 and ns >= 0 and ns < 1000000000, "clock_gettime")
local before = os.clock()
posix.sleep(0.1)
check(select(1, posix.clock_gettime()) >= s, "sleep")
check(os.clock() - before < 0.1, "sleep does not use the CPU")

-- ace.
local procs = ace.ps()
local me
for _, p in ipairs(procs) do if p.pid == posix.getpid() then me = p end end
check(me ~= nil and me.name == "lua" and me.state == "running" and me.mem_psram > 0, "ps")
local mounts = ace.mounts()
check(mounts[1] ~= nil and mounts[1].path == "/sys" and mounts[1].read_only, "mounts")
check(math.type(ace.open_files()) == "integer", "open_files")
check(ace.path_resolve("/sd/a", "../b/./c") == "/sd/b/c", "path_resolve")
check(ace.path_resolve("/", ("x"):rep(300)) == nil, "path_resolve too long")
check(type(ace.sd_present()) == "boolean", "sd_present")
if ace.sd_present() then
  local info = ace.sd_info()
  check(info ~= nil and info.size == info.sectors * 512, "sd_info")
  local parts = ace.partitions()
  check(parts ~= nil and #parts >= 1, "partitions")
end
check(ace.tty_is_shown(1) ~= nil, "tty_is_shown")

print(string.format("syscalls.lua: %d passed, %d failed", passed, failed))
if failed > 0 then os.exit(1) end
