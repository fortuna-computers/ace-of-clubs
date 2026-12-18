# Hex editor (task 9.16b): `hexedit` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list` (Untitled, a missing file's name), a file too big refused with a
# box and an Untitled window, going away with the program, then the card back
# in terminal mode,. The menus, editing, saving and the look are by hand
# (COVERAGE.md "Checks by hand").
% needs card
% timeout 90

$ hexedit a b; echo $?
usage: hexedit [file]
2
$ hexedit
...
~ hexedit: can't reach the window manager: .*
? 1

$ lua -e 'f = io.open("big.bin", "w") for i = 1, 1100 do f:write(string.rep("x", 1000)) end f:close()'
$ ls -l big.bin | grep -c 1100000
1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- Untitled
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/hexedit"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, \d+,\d+ 574x360.* "Untitled - Hex Editor"
...

# --- a file that doesn't exist yet
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/hexedit","hx.bin"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "hx.bin - Hex Editor"
...

# --- 1.1 MB: a box says so (checked by hand), then an Untitled window
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/hexedit","big.bin"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Untitled - Hex Editor"
...

$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1
$ ls /mq
init

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns

