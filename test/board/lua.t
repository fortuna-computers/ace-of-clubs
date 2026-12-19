# Lua 5.5.1: scripts, standard libraries, the OS bindings, C modules.
% timeout 30

$ lua -v
~ Lua 5\.5\.1 .*
$ lua -e 'print(1 + 2, 2^10, 7 // 2, 7 % 3, math.type(1), math.type(1.0))'
3	1024.0	3	1	integer	float
$ lua -e 'print(("hello"):upper(), string.format("%05.1f|%q", 3.14159, "a\nb"))'
HELLO	003.1|"a\
b"
$ lua -e 'local t = {} for i = 1, 10 do t[i] = i * i end print(#t, table.concat(t, ",", 1, 5))'
10	1,4,9,16,25
$ lua -e 'print(string.gsub("hello world", "o", "0"))'
hell0 w0rld	2
$ lua -e 'print(utf8.len("ação"), utf8.char(26085, 26412))'
4	日本
$ lua -e 'local co = coroutine.wrap(function() for i = 1, 3 do coroutine.yield(i) end end) print(co(), co(), co())'
1	2	3
$ lua -e 'print(pcall(error, "boom"))'
false	boom
$ lua -e 'error("uncaught")'; echo $?
~ lua: .*uncaught
...
1
$ lua -e 'local t = {} for i = 1, 50000 do t[i] = tostring(i) end print(#t, collectgarbage("count") > 0)'
50000	true
$ lua -e 'local ace = require("ace") local m = ace.mem_info() print(m.psram.total > m.psram.free, m.internal.largest <= m.internal.free)'
true	true
$ lua -e 'local a=require("ace") for _,m in ipairs{"sram","psram","flash"} do local p=a.mem_parts(m) io.write(#p," ",p[1].name," ",p[6].name," ",p[6].kind,";") end print()'
6 System Free free;6 Programs Free free;6 Boot ROM disk room free;
$ lua -e 'local a=require("ace") local function P() return a.mem_parts("psram")[1].bytes end local x=P() local s=("x"):rep(1<<20) local y=P() s=nil collectgarbage() print(y-x>=1<<20, P()<y)'
true	true
$ lua -e 'local ok, err = pcall(require("ace").mem_parts, "disk") print(ok, err:match("invalid option") ~= nil)'
false	true
$ lua -e 'local ace = require("ace") local c = ace.cpu_times() print(#c.busy, #c.total, c.busy[1] <= c.total[1], c.busy[2] <= c.total[2])'
2	2	true	true
$ lua -e 'local t = require("ace").temperature() print(math.type(t), t > 10 and t < 90)'
float	true
$ lua -e 'print(os.time() > 1700000000, type(os.clock()), os.getenv("HOME"))'
true	number	/sd/home
$ lua -e 'print(os.date("%Y") >= "2025")'
true

# --- files
$ lua -e 'local f = assert(io.open("l.txt", "w")) f:write("line1\n", 42, "\n") f:close() for l in io.lines("l.txt") do print(l) end'
line1
42
$ lua -e 'print(io.open("/nonexistent/x", "r"))'
nil	/nonexistent/x: No such file or directory	2
$ lua -e 'local f = io.tmpfile() f:write("tmp") f:seek("set") print(f:read("a"))'
tmp
$ lua -e 'print(os.remove("l.txt"), io.open("l.txt"))'
true	nil	l.txt: No such file or directory	2
$ lua -e 'print(os.rename("nope", "x"))'
nil	No such file or directory	2

# --- os.execute, scripts, stdin
$ lua -e 'print(os.execute("echo from-sh; exit 3"))'
from-sh
nil	exit	3
$ lua -e 'print(os.execute("true"))'
true	exit	0
$ printf 'print("script", ...)\nos.exit(5)\n' > s.lua; lua s.lua a b; echo $?
script	a	b
5
$ printf 'x = 1 +\n' > bad.lua; lua bad.lua; echo $?
~ lua: bad\.lua:.*
...
1
$ echo 'print(io.read("l"))' > rd.lua; echo piped | lua rd.lua
piped
$ echo 'print(1+1)' | lua -
2

# --- C modules and require
$ lua /sd/tests/dltest.lua
...
~ dltest\.lua: \d+ passed, 0 failed
$ lua /sd/tests/syscalls.lua
...
~ syscalls\.lua: \d+ passed, 0 failed
$ lua -e 'local ace = require("ace") print(type(ace.reboot) .. " " .. type(ace.halt))'
function function
$ ls /sys/lualib | sort
ace.d.tl
ace.so
argparse.lua
game.d.tl
game.so
ltn12.d.tl
ltn12.lua
lua55.d.tl
mbox.lua
mime
mime.d.tl
mime.lua
posix.d.tl
posix.so
socket
socket.d.tl
socket.lua
ssl
ssl.d.tl
ssl.lua
tl.lua
tl_build.lua
tl_refs.lua
tl_run.lua
tl_stdlib.luac
ui.d.tl
ui.so
$ printf 'return {v = 42}\n' > mymod.lua; lua -e 'package.path = "./?.lua" print(require("mymod").v)'
42
$ lua -e 'print(pcall(require, "nosuchmodule"))'
~ false\s+module 'nosuchmodule' not found:.*
...
