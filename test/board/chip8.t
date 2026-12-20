# chip8 (task 14.27c): options, errors, the headless -t mode against the host test's
# snapshots (a count of lit pixels; the board has no md5sum), and the window against the real window manager.
# Playing (keys, buzzer, speed, full screen) is by hand.
% needs card
% timeout 90

$ chip8; echo $?
~ usage: chip8 .*
...
2
$ chip8 -m bogus /sys/chip8/pong.ch8; echo $?
~ usage: chip8 .*
...
2
$ chip8 -s 0 /sys/chip8/pong.ch8; echo $?
~ usage: chip8 .*
...
2
$ chip8 -q +bogus -t 1 /sys/chip8/pong.ch8; echo $?
chip8: -q: unknown quirk 'bogus'
2
$ chip8 -q bogus -t 1 /sys/chip8/pong.ch8; echo $?
chip8: -q: 'bogus' is not +name or -name
2
$ chip8 -t 1 /sys/chip8/nope.ch8; echo $?
chip8: /sys/chip8/nope.ch8: No such file or directory
1

# --- headless: the screen as text, the same as the host test's snapshots
$ chip8 -t 100 -s 500 /sys/chip8/tests/2-ibm-logo.ch8 | tr -cd '#' | wc -c
~ \s*230
$ chip8 -t 100 -s 500 /sys/chip8/tests/2-ibm-logo.ch8 | wc -l
32
$ chip8 -t 100 -s 500 -m schip /sys/chip8/tests/2-ibm-logo.ch8 | tr -cd '#' | wc -c
~ \s*920
$ chip8 -t 100 -s 500 -m xochip /sys/chip8/tests/1-chip8-logo.ch8 | tr -cd '1' | wc -c
~ \s*2080
$ chip8 -t 200 -s 500 /sys/chip8/tests/3-corax-plus.ch8 | tr -cd '#' | wc -c
~ \s*563
$ chip8 -t 100 -s 500 -q +vblank,-clip /sys/chip8/tests/2-ibm-logo.ch8 | grep -c '#'
~ [1-9]\d*

# --- a halted program: the error on stderr, exit 1
$ lua -e 'f = io.open("bad.ch8", "wb") f:write("\x50\x01") f:close()'
$ chip8 -t 3 bad.ch8 > bad.out; echo $?
~ chip8: bad.ch8: bad opcode.*
1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens with its title and goes away with the program
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/chip8","/sys/chip8/brix.ch8"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "CHIP-8: brix.ch8.*"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- an XO-CHIP game too (a 64 KB core is on the program's side, not the WM's)
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/chip8","/sys/chip8/civiliz8n.xo8"}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "CHIP-8: civiliz8n.xo8.*"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1
