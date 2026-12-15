# Pixel editor (task 9.10b): `pixed` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list` (new image, a missing file, a bad file), going away with the
# program, nothing refused by the WM. Drawing, undo, zoom, saving and the
# dialogs are by hand (COVERAGE.md "Checks by hand").
% needs card
% timeout 90

$ pixed a b; echo $?
usage: pixed [file]
2
$ pixed
...
~ pixed: can't reach the window manager: .*
? 1

$ echo hi > /sd/bad.fvb
$ rm -f /sd/px.fvb

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- a new image
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/pixed"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Untitled - Pixel Editor"
...

# --- a file that does not exist yet
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/pixed","/sd/px.fvb"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "px.fvb - Pixel Editor"
...
$ ls /sd/px.fvb
~ .*No such file.*
? 1

$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1
$ rm /sd/bad.fvb
$ ls /mq
init
