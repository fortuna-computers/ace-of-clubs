# I2C GUI app (task 10.2): `i2cgui` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening (it scans at start) with
# its title in `wm list`, going away with the program, nothing refused by the
# WM, then the card back in terminal mode. Scanning with a device, Read,
# Write, the 0x68 error and the look are by hand.
% needs card
% timeout 60

$ i2cgui x; echo $?
usage: i2cgui
2
$ i2cgui
...
~ i2cgui: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the window opens, and goes with the program
$ lua /sd/tests/bt.lua spawn i2cgui0 /sys/wm/i2cgui
$ lua /sd/tests/bt.lua wait-window I2C
...
~ window \d+: client \d+, .* "I2C"
...
$ lua /sd/tests/bt.lua stop i2cgui0
$ lua /sd/tests/bt.lua wait-no-window I2C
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
