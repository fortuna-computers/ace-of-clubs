# IDE (task 9.5e2): `ide <folder>` against the real window manager and card:
# usage (exit 2), a missing folder and a file (exit 1), no WM (exit 1), the
# window opening on a project folder with its title in `wm list` and nothing
# on its stderr (the tree read the folder), going away with the program, then
# the card back in terminal mode. The tree, tabs, editing, saving and the
# right-click menu are by hand (COVERAGE.md "Checks by hand").
% needs card
% timeout 60

$ ide; echo $?
usage: ide <folder>
2
$ ide nothere; echo $?
~ ide: nothere: .*
1
$ mkdir -p idetest/sub
$ echo 'print("hi")' > idetest/main.lua
$ echo 'return 1' > idetest/sub/a.lua
$ echo x > idetest/.hidden
$ ide idetest/main.lua; echo $?
ide: idetest/main.lua: Not a directory
1
$ ide idetest
...
~ ide: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens on the folder, and goes with the program
$ lua -e 'P=require("posix") f=P.open("ide.log","w") w=P.spawn({"/sys/wm/ide","idetest/"},{stderr=f}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "idetest - IDE"
...
$ wc -c < ide.log
~ \s*0
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1
$ ls /mq

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
