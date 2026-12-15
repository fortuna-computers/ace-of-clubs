# Calculator (task 9.4c): `calc` against the real window manager and card:
# usage (exit 2), no WM (exit 1), a window titled "Calculator" in each mode
# (Standard, `-p` Programmer) going away with the program, nothing refused by
# the WM, then the card back in terminal mode. The buttons, the keys and the
# View menu are by hand (the engines are host-tested).
% needs card
% timeout 60

$ calc x; echo $?
usage: calc [-p]
2
$ calc
...
~ calc: can't reach the window manager: .*
? 1

$ ls /sys/wm/calc
/sys/wm/calc

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- Standard: the window opens, and goes with the program
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/calc"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Calculator"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Programmer
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/calc","-p"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Calculator"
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
