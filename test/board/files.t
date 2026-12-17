# File manager (task 9.9c): `files` against the real window manager and card:
# usage (exit 2), no WM (exit 1), a bad folder, the window opening with its
# title from the start folder in `wm list`, going away with the program,
# nothing refused by the WM, then the card back in terminal mode. Navigation,
# open, new folder, rename and delete are by hand (COVERAGE "Checks by hand").
% needs card
% timeout 60

$ files a b; echo $?
usage: files [folder]
2
$ files
...
~ files: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- a folder that doesn't exist
$ files /nonexistent; echo $?
files: /nonexistent: not a folder you can open
1

# --- no argument: the window starts in $HOME
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/files"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "/sd/home - File Manager"
...

# --- the window opens, titled by its folder, and goes with the program
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/files", "/sys"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "/sys - File Manager"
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
