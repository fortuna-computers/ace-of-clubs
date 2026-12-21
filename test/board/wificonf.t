# Wi-Fi config app (task 9.4a): `wificonf` against the real window manager and
# card: usage (exit 2), no WM (exit 1), the window opening with its start-up
# scan running and its title in `wm list`, going away with the program, nothing
# refused by the WM, then the card back in terminal mode. The list, connecting,
# on/off, Forget and the drop-down's Configure... are by hand.
% needs card
% timeout 60

$ wificonf x; echo $?
usage: wificonf
2
$ wificonf
...
~ wificonf: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the window opens (the start-up scan runs), and goes with the program
$ lua /sd/tests/bt.lua spawn wificonf0 /sys/wm/wificonf
$ lua /sd/tests/bt.lua wait-window Wi-Fi
...
~ window \d+: client \d+, .* "Wi-Fi"
...
$ lua /sd/tests/bt.lua stop wificonf0
$ lua /sd/tests/bt.lua wait-no-window Wi-Fi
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
