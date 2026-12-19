# frotz (tasks 14.28c, 14.28d): the Z-machine player's window against the real window manager and
# card: usage (exit 2), a missing story and a version 6 story (exit 1, the message on stderr),
# no WM (exit 1), the window "Frotz - zork1" opens with nothing on stderr and nothing refused by
# the WM, then the card is back in terminal mode. Playing is by hand (the battery cannot type
# into a window; 14.28e: the picker's folder and index log): COVERAGE "Checks by hand". The model and the key, color and input-line logic
# are host-tested (test_zscreen_text, test_zmap).
% needs card
% timeout 90

$ frotz a b
usage: frotz [STORY|DIR]
? 2
$ frotz /nope.z5
...
~ frotz: can't open /nope.z5: .*
...
? 1
$ lua -e 'f = io.open("v6.z5", "wb") f:write("\6", string.rep("\0", 63)) f:close()'
$ frotz v6.z5
...
~ frotz: v6.z5: version 6 stories are not supported
...
? 1
$ frotz /sys/zcode/zork1.z3
...
~ frotz: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens
$ lua -e 'P=require("posix") e=P.open("fz.err","w") w=P.spawn({"/sys/wm/frotz", "/sys/zcode/zork1.z3"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Frotz - zork1"
...
$ grep -c . fz.err
0
? 1
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the picker: a folder with a bad index line lists its stories and logs the line
$ mkdir pk
$ cp /sys/zcode/905.z5 pk/a.z5
$ printf '# titles\na.z5 Alpha\nbroken\n' > pk/zcode.txt
$ lua -e 'P=require("posix") e=P.open("pk.err","w") w=P.spawn({"/sys/wm/frotz", "pk"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Frotz"
...
$ cat pk.err
frotz: zcode.txt:3: no title after the file name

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
