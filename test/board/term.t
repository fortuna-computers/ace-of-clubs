# Terminal program (task 9.3a): `term` opens a window with the terminal widget
# (sdk/ui/term/) and runs a command on a pty. The widget's behavior (colors,
# keys, painting) is host-tested (sdk/ui/test/test_ui_term.c); this checks the
# program against the real window manager and card: usage and refusals, a
# command running in a window (its exit status becomes term's, the window goes
# with it, nothing refused by the WM), and the command ending with term (the
# pty hangs up). Typing into the window, colors and resizing are by hand.
% needs card
% timeout 60

$ term -g 3x; echo $?
usage: term [-g ROWSxCOLS] [command [args...]]
2
$ term
...
~ term: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- a command that ends: the window closes, its status is term's
$ term -g 10x40 /sd/tests/hello; echo $?
0
$ term -g 5x20 /sys/sh/sh -c 'exit 7'; echo $?
7
$ term /sys/nosuch; echo $?
~ term: can't run /sys/nosuch: .*
127
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- a text theme (18.7.1e): the key is the command's name; a themed window runs its command
$ config set hello.text_theme green
$ term -g 10x40 /sd/tests/hello; echo $?
0
$ config unset hello.text_theme
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the window stays while the command runs; term going away hangs the pty up
$ lua -e 'P = require("posix") A = require("ace") t = P.spawn({"/sys/wm/term", "-g", "5x20", "/sd/tests/count", "60"}) function counting() n = 0 for _, p in ipairs(A.ps()) do if p.name == "count" and p.state == "running" then n = n + 1 end end return n end for i = 1, 50 do if counting() == 1 then break end P.sleep(0.1) end print("before", counting()) P.kill(t, 15) P.wait(t) for i = 1, 50 do if counting() == 0 then break end P.sleep(0.1) end print("after", counting())'
before	1
after	0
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
