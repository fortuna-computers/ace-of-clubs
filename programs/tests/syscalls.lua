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

-- Audio (skipped without it) and I2C.
local EINVAL, EACCES, ENXIO, ESTALE = 22, 13, 6, 133
local function fails_with(errno, r, msg, e) return r == nil and e == errno end
local vol, vmsg, verr = ace.audio_volume()
if vol == nil then
  print("skip: no audio (" .. tostring(vmsg) .. ")")
else
  check(ace.beep() == true, "beep")
  check(ace.audio_set_volume(37) == true and ace.audio_volume() == 37, "audio volume")
  ace.audio_set_volume(vol)
  check(fails_with(EINVAL, ace.audio_set_volume(101)), "volume 101 is EINVAL")
  local sp = ace.audio_speaker()
  check(type(sp) == "boolean" and ace.audio_set_speaker(sp) == true, "speaker")
  check(not pcall(ace.audio_set_speaker, 1), "speaker needs a boolean")
  local h = ace.synth_play("square", 440, 10)
  check(math.type(h) == "integer" and h >= 16, "synth_play: " .. tostring(h))
  check(ace.synth_set(h, 880, 10) == true, "synth_set")
  check(ace.synth_release(h) == true, "synth_release")
  check(fails_with(ESTALE, ace.synth_release(h)), "second synth_release is ESTALE")
  check(not pcall(ace.synth_play, "saw", 440, 10), "unknown wave raises")
  check(math.type(ace.synth_play("sine", 440, 10, {attack = 0, decay = 50, sustain = 0})) == "integer",
        "synth_play with an envelope")
  check(fails_with(EINVAL, ace.synth_play("sine", 10, 10)), "synth_play hz 10 is EINVAL")
  local hh = ace.synth_play("triangle", 440, 10, nil, "high")
  check(math.type(hh) == "integer", "synth_play high priority")
  if hh then ace.synth_release(hh) end
  local fd = ace.pcm_open(8000, 8, 1)
  check(math.type(fd) == "integer", "pcm_open")
  if fd then
    check(posix.write(fd, string.rep("\128", 800)) == 800, "pcm write")
    check(posix.close(fd) == true, "pcm close")
  end
  check(fails_with(EINVAL, ace.pcm_open(7000, 8, 1)), "pcm_open rate 7000 is EINVAL")
end

local found = ace.i2c_scan()
if found == nil then
  print("skip: no I2C")
else
  local listed = {}
  for _, a in ipairs(found) do listed[a] = true end
  check(listed[0x68], "i2c_scan lists 0x68")
  check(fails_with(EACCES, ace.i2c_transfer(0x68, "\0", 1)), "i2c 0x68 is EACCES")
  check(fails_with(EINVAL, ace.i2c_transfer(0x80, "\0")), "i2c address 0x80 is EINVAL")
  check(fails_with(EINVAL, ace.i2c_transfer(0x50, "", 0)), "i2c both lengths 0 is EINVAL")
  check(fails_with(EINVAL, ace.i2c_transfer(0x50, "\0", 2000)), "i2c rxlen 2000 is EINVAL")
  check(not pcall(ace.i2c_transfer, 0x50, "\0", -1), "i2c negative rxlen raises")
  for a = 0x77, 0x08, -1 do
    if not listed[a] then
      check(fails_with(ENXIO, ace.i2c_transfer(a, "\0")), "i2c free address is ENXIO")
      break
    end
  end
end

-- posix gaps (5.2b): nonblock, dup, openpty, getentropy, fsync
do
  local EAGAIN, EBADF = 11, 9
  -- pipes ignore O_NONBLOCK in the kernel (queues and sockets keep it): use a queue
  local q = posix.mq_open("/nbtest", "rwc")
  check(posix.nonblock(q) == false, "nonblock reports false")
  check(posix.nonblock(q, true) == true and posix.nonblock(q) == true, "nonblock on")
  check(fails_with(EAGAIN, q:read()), "nonblocking read is EAGAIN")
  check(q:nonblock(false) == false, "nonblock off")
  q:close(); posix.mq_unlink("/nbtest")
  local r, w = posix.pipe()
  w:write("x")
  check(r:read() == "x", "pipe read")

  local d = posix.dup(w)
  check(tostring(d):find("^posix.fd") ~= nil and d:fileno() ~= w:fileno(), "dup is a new fd")
  check(d:write("y") == 1 and r:read() == "y", "write through a dup")
  local r2, w2 = posix.pipe()
  check(posix.dup2(w, w2:fileno()) == true, "dup2")
  check(w2:write("z") == 1 and r:read() == "z", "write through dup2's target lands in the first pipe")
  check(fails_with(EBADF, posix.dup(99)), "dup of a bad fd is EBADF")
  w:close(); d:close(); w2:close()
  check(r:read() == "", "end of file once every copy is closed")
  r:close(); r2:close()

  local m, s = posix.openpty(24, 80)
  local rows, cols = posix.winsize(s)
  check(rows == 24 and cols == 80, "openpty size: " .. tostring(rows) .. "x" .. tostring(cols))
  m:write("hi\n")
  check(s:read() == "hi\n", "pty master to slave")
  s:write("ok")
  check((m:read() or ""):find("ok", 1, true) ~= nil, "pty slave to master")
  check(not pcall(posix.openpty, 0, 80), "openpty with 0 rows raises")
  m:close(); s:close()

  check(#posix.getentropy(16) == 16, "getentropy 16 bytes")
  check(posix.getentropy(16) ~= posix.getentropy(16), "getentropy differs")
  check(posix.getentropy(0) == "", "getentropy 0")
  check(fails_with(EINVAL, posix.getentropy(257)), "getentropy 257 is EINVAL")

  local f = posix.open("fsync.tmp", "w")
  check(posix.fsync(f) == true and f:sync() == true, "fsync on a file")
  f:close(); os.remove("fsync.tmp")
  r, w = posix.pipe()
  check(fails_with(EINVAL, posix.fsync(w)), "fsync on a pipe is EINVAL")
end

print(string.format("syscalls.lua: %d passed, %d failed", passed, failed))
if failed > 0 then os.exit(1) end
