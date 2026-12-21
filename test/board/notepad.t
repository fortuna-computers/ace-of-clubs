# Notepad (task 9.4d3): `notepad` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list` (Untitled, a missing file's name), a file too big refused with a
# box and an Untitled window, going away with the program, then the card back
# in terminal mode, and the [notepad] defaults. The menus, editing, saving and the look are by hand
# (COVERAGE.md "Checks by hand").
% needs card
% timeout 90

$ notepad a b; echo $?
usage: notepad [file]
2
$ notepad
...
~ notepad: can't reach the window manager: .*
? 1

$ lua -e 'f = io.open("big.txt", "w") f:write(string.rep("x", 70000)) f:close()'
$ ls -l big.txt | grep -c 70000
1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- Untitled
$ lua /sd/tests/bt.lua spawn np /sys/wm/notepad
$ lua /sd/tests/bt.lua wait-window 'Untitled - Notepad'
...
~ window \d+: client \d+, .* "Untitled - Notepad"
...
$ lua /sd/tests/bt.lua stop np
$ lua /sd/tests/bt.lua wait-no-window 'Untitled - Notepad'

# --- a file that doesn't exist yet
$ lua /sd/tests/bt.lua spawn np /sys/wm/notepad np.txt
$ lua /sd/tests/bt.lua wait-window 'np.txt - Notepad'
...
~ window \d+: client \d+, .* "np.txt - Notepad"
...
$ lua /sd/tests/bt.lua stop np
$ lua /sd/tests/bt.lua wait-no-window 'np.txt - Notepad'

# --- 70 KB: a box says so (checked by hand), then an Untitled window
$ lua /sd/tests/bt.lua spawn np /sys/wm/notepad big.txt
$ lua /sd/tests/bt.lua wait-window 'Notepad'
...
~ window \d+: client \d+, .* "(Notepad|Untitled - Notepad)"
...
$ lua /sd/tests/bt.lua stop np
$ lua /sd/tests/bt.lua wait-no-window 'Notepad'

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

# --- the [notepad] defaults (9.4d4); the commands are by hand
$ config get notepad.wrap
1
$ config get notepad.statusbar
1
