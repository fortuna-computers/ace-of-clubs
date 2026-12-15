# Synthesizer program (task 11.9b): `synth` against the real window manager and
# card: usage (exit 2), no WM (exit 1), a window titled "Synthesizer" going
# away with the program, nothing refused by the WM, then the card back in
# terminal mode. The notes, the sliders and the piano are by hand.
% needs card
% timeout 60

$ synth x; echo $?
usage: synth
2
$ synth
...
~ synth: can't reach the window manager: .*
? 1

$ ls /sys/wm/synth
/sys/wm/synth

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens, and goes with the program
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/synth"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Synthesizer"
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
