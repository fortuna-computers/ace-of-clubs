# The games (task 9.4e): each game against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in `wm list`,
# going away with the program, nothing refused by the WM. Playing (rules, sound,
# pausing, high scores) is by hand.
% needs card
% timeout 90

$ /sys/games/snake x; echo $?
usage: snake
2
$ /sys/games/drop x; echo $?
usage: drop
2
$ /sys/games/lander x; echo $?
usage: lander
2
$ /sys/games/swarm x; echo $?
usage: swarm
2
$ /sys/games/solitaire x; echo $?
usage: solitaire [-3] [-s seed]
2
$ /sys/games/solitaire -s; echo $?
usage: solitaire [-3] [-s seed]
2
$ /sys/games/snake
~ snake: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- Snake opens its window, and the window goes with the program
$ lua -e 'P=require("posix") w=P.spawn({"/sys/games/snake"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Snake.*"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Drop the same
$ lua -e 'P=require("posix") w=P.spawn({"/sys/games/drop"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Drop.*"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Lander the same
$ lua -e 'P=require("posix") w=P.spawn({"/sys/games/lander"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Lander.*"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Swarm the same
$ lua -e 'P=require("posix") w=P.spawn({"/sys/games/swarm"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Swarm.*"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Solitaire the same, with a fixed deal
$ lua -e 'P=require("posix") w=P.spawn({"/sys/games/solitaire","-3","-s","1"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Solitaire.*"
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
