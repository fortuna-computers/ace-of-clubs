# Settings app (task 9.4f): `settings` against the real window manager and
# card: usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list`, going away with the program, nothing refused by the WM, the
# built-in themes on /sys, then the card back in terminal mode. The pages,
# Apply, Revert, Restore defaults and the unsaved-edit prompt are by hand.
% needs card
% timeout 60

$ settings x; echo $?
usage: settings
2
$ settings
...
~ settings: can't reach the window manager: .*
? 1

$ ls /sys/etc/themes
classic.conf
dark.conf
high-contrast.conf

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the window opens, and goes with the program
$ lua /sd/tests/bt.lua spawn settings0 /sys/wm/settings
$ lua /sd/tests/bt.lua wait-window Settings
...
~ window \d+: client \d+, .* "Settings"
...
$ lua /sd/tests/bt.lua stop settings0
$ lua /sd/tests/bt.lua wait-no-window Settings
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
