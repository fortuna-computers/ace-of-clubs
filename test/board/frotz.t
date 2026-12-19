# frotz (task 14.28c): the Z-machine screen widget's demo window against the real window
# manager and card: usage (exit 2), no WM (exit 1), the window "Frotz" opens with nothing on
# stderr and nothing refused by the WM, then the card is back in terminal mode. The look
# (styles, colors, rewrapping, scrollbar) is by hand: COVERAGE "Checks by hand". The model is
# host-tested (test_zscreen_text).
% needs card
% timeout 90

$ frotz a
usage: frotz
? 2
$ frotz
...
~ frotz: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens
$ lua -e 'P=require("posix") e=P.open("fz.err","w") w=P.spawn({"/sys/wm/frotz"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Frotz"
...
$ grep -c . fz.err
0
? 1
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
