# I2C GUI app (task 10.2): `i2cgui` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening (it scans at start) with
# its title in `wm list`, going away with the program, nothing refused by the
# WM, then the card back in terminal mode. Scanning with a device, Read,
# Write, the 0x68 error and the look are by hand.
% needs card
% timeout 60

$ i2cgui x; echo $?
usage: i2cgui
2
$ i2cgui
...
~ i2cgui: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens, and goes with the program
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/i2cgui"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "I2C"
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
