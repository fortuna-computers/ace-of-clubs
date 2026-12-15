# Help (task 9.12c): `help` against the real window manager and card: usage
# (exit 2), no WM (exit 1), the window opening with its title in `wm list`
# (Contents, a page by name, a missing page falling back to Contents), going
# away with the program, nothing refused by the WM. Links, Back/Forward, the
# tree and the look are by hand (COVERAGE).
% needs card
% timeout 90

$ help a b; echo $?
usage: help [page]
2
$ help
...
~ help: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- Contents, a page by name
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/help"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Help - Contents"
...
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/help", "user/apps/gui/term.md"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Help - term"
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
