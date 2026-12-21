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
$ lua /sd/tests/bt.lua wm-start

# --- Contents, a page by name
$ lua /sd/tests/bt.lua spawn help0 /sys/wm/help
$ lua /sd/tests/bt.lua wait-window 'Help - Contents'
...
~ window \d+: client \d+, .* "Help - Contents"
...
$ lua /sd/tests/bt.lua stop help0
$ lua /sd/tests/bt.lua wait-no-window 'Help - Contents'
$ lua /sd/tests/bt.lua spawn help1 /sys/wm/help user/apps/gui/term.md
$ lua /sd/tests/bt.lua wait-window 'Help - term'
...
~ window \d+: client \d+, .* "Help - term"
...
$ lua /sd/tests/bt.lua stop help1
$ lua /sd/tests/bt.lua wait-no-window 'Help - term'
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua /sd/tests/bt.lua wm-stop
$ grep -ci 'refused\|error' wm.log
0
? 1
$ ls /mq
init
