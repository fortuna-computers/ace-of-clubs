# Wikipedia window (task 17.15c): `wiki` against the real window manager and card.
# Usage (exit 2), no WM (exit 1); with the WM: the window opens, titled "Wikipedia", and the WM
# refused nothing. Search, articles, links and Back need the network and the card's screen:
# by hand (COVERAGE "Checks by hand"); the API readers and the link rules are host-tested.
% needs card
% timeout 90

$ wiki -x; echo $?
usage: wiki [TITLE]
2
$ wiki
...
~ wiki: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens with the hint and stays up
$ lua -e 'P=require("posix") e=P.open("wk.err","w") w=P.spawn({"/sys/wm/wiki"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Wikipedia"
...
$ cat wk.err | wc -l
0

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1
$ ls /mq
init

# --- the card is in terminal mode again
$ /sd/tests/winsize
~ \d+ rows, \d+ columns
