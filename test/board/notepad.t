# Notepad (task 9.4d3): `notepad` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list` (Untitled, a missing file's name), a file too big refused with a
# box and an Untitled window, going away with the program, then the card back
# in terminal mode, and the [notepad] defaults. The menus, editing, saving and the look are by hand
# (COVERAGE.md "Checks by hand").
% needs card
% timeout 90

$ notepad a b; echo $?
usage: notepad [file]
2
$ notepad
...
~ notepad: can't reach the window manager: .*
? 1

$ lua -e 'f = io.open("big.txt", "w") f:write(string.rep("x", 70000)) f:close()'
$ ls -l big.txt | grep -c 70000
1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- Untitled
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/notepad"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Untitled - Notepad"
...

# --- a file that doesn't exist yet
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/notepad","np.txt"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "np.txt - Notepad"
...

# --- 70 KB: a box says so (checked by hand), then an Untitled window
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/notepad","big.txt"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "(Notepad|Untitled - Notepad)"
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

# --- the [notepad] defaults (9.4d4); the commands are by hand
$ config get notepad.wrap
1
$ config get notepad.statusbar
1
$ config get notepad.font
0
