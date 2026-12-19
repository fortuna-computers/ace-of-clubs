# The screen saver (task 9.29): the starfield program against the real card:
# usage (exit 2), full screen with no WM (it opens the card itself), and
# its window under the WM. How it looks is by hand.
% needs card
% timeout 300

$ /sys/scrsavers/starfield x; echo $?
usage: starfield
2

# --- no WM: it takes the card, keeps running, and gives the card back when killed
$ lua -e 'P=require("posix") w=P.spawn({"/sys/scrsavers/starfield"}) P.sleep(2) print(P.wait(w, true)) P.kill(w,15) P.wait(w) P.sleep(1)'
0
$ /sd/tests/winsize
~ \d+ rows, \d+ columns

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- under the WM it opens and goes away with the program
$ lua -e 'P=require("posix") w=P.spawn({"/sys/scrsavers/starfield"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Starfield.*"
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
$ /sd/tests/winsize
~ \d+ rows, \d+ columns

# --- the WM starts it after idle minutes (9.29b)
$ config set wm.screensaver_minutes 1
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end P.sleep(75) print(P.stat("/mq/wm") ~= nil)'
true
$ grep -c 'screensaver: started' wm.log
1
$ lua -e 'P=require("posix") P.wait(P.spawn({"/sys/wm/wm","list"}))'
...
~ window \d+: client \d+, .* "Starfield.*"
...
$ wm list > sv.txt
$ lua -e 'P = require("posix") s = io.open("sv.txt"):read("a") sv = tonumber(s:match("client (%d+),[^\n]*Starfield")) P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end P.kill(sv, 15) P.sleep(2) print(P.stat("/mq/wm") == nil)'
true
$ ls /mq
init

# --- a name with no file: logged, no window, no crash
$ config set wm.screensaver nosuchsaver
$ lua -e 'P = require("posix") f = P.open("wm2.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end P.sleep(75) print(P.stat("/mq/wm") ~= nil)'
true
$ grep -c "screensaver: couldn't start" wm2.log
1
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ config unset wm.screensaver_minutes
$ config unset wm.screensaver
