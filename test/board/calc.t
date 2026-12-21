# Calculator (task 9.4c): `calc` against the real window manager and card:
# usage (exit 2), no WM (exit 1), a window titled "Calculator" in each mode
# (Standard, `-p` Programmer) going away with the program, nothing refused by
# the WM, then the card back in terminal mode. The buttons, the keys and the
# View menu are by hand (the engines are host-tested).
% needs card
% timeout 60

$ calc x; echo $?
usage: calc [-p]
2
$ calc
...
~ calc: can't reach the window manager: .*
? 1

$ ls /sys/wm/calc
/sys/wm/calc

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- Standard: the window opens, and goes with the program
$ lua /sd/tests/bt.lua spawn calc0 /sys/wm/calc
$ lua /sd/tests/bt.lua wait-window Calculator
...
~ window \d+: client \d+, .* "Calculator"
...
$ lua /sd/tests/bt.lua stop calc0
$ lua /sd/tests/bt.lua wait-no-window Calculator
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Programmer
$ lua /sd/tests/bt.lua spawn calc1 /sys/wm/calc -p
$ lua /sd/tests/bt.lua wait-window Calculator
...
~ window \d+: client \d+, .* "Calculator"
...
$ lua /sd/tests/bt.lua stop calc1
$ lua /sd/tests/bt.lua wait-no-window Calculator
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua /sd/tests/bt.lua wm-stop
$ grep -ci 'refused\|error' wm.log
0
? 1
$ ls /mq
init

# --- the card is in terminal mode again
$ /sd/tests/winsize
~ \d+ rows, \d+ columns
