# File manager (task 9.9c): `files` against the real window manager and card:
# usage (exit 2), no WM (exit 1), a bad folder, the window opening with its
# title from the start folder in `wm list`, going away with the program,
# nothing refused by the WM, then the card back in terminal mode. Navigation,
# open, new folder, rename and delete are by hand (COVERAGE "Checks by hand").
% needs card
% timeout 60

$ files a b; echo $?
usage: files [folder]
2
$ files
...
~ files: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- a folder that doesn't exist
$ files /nonexistent; echo $?
files: /nonexistent: not a folder you can open
1

# --- no argument: the window starts in $HOME
$ lua /sd/tests/bt.lua spawn files0 /sys/wm/files
$ lua /sd/tests/bt.lua wait-window '/sd/home - File Manager'
...
~ window \d+: client \d+, .* "/sd/home - File Manager"
...
$ lua /sd/tests/bt.lua stop files0
$ lua /sd/tests/bt.lua wait-no-window '/sd/home - File Manager'

# --- the window opens, titled by its folder, and goes with the program
$ lua /sd/tests/bt.lua spawn files1 /sys/wm/files /sys
$ lua /sd/tests/bt.lua wait-window '/sys - File Manager'
...
~ window \d+: client \d+, .* "/sys - File Manager"
...
$ lua /sd/tests/bt.lua stop files1
$ lua /sd/tests/bt.lua wait-no-window '/sys - File Manager'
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
