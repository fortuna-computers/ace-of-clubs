# Hex editor (task 9.16b): `hexedit` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list` (Untitled, a missing file's name), a file too big refused with a
# box and an Untitled window, going away with the program, then the card back
# in terminal mode,. The menus, editing, saving and the look are by hand
# (COVERAGE.md "Checks by hand").
% needs card
% timeout 90

$ hexedit a b; echo $?
usage: hexedit [file]
2
$ hexedit
...
~ hexedit: can't reach the window manager: .*
? 1

$ lua -e 'f = io.open("big.bin", "w") for i = 1, 1100 do f:write(string.rep("x", 1000)) end f:close()'
$ ls -l big.bin | grep -c 1100000
1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- Untitled
$ lua /sd/tests/bt.lua spawn hexedit0 /sys/wm/hexedit
$ lua /sd/tests/bt.lua wait-window 'Untitled - Hex Editor'
...
~ window \d+: client \d+, \d+,\d+ 574x360.* "Untitled - Hex Editor"
...
$ lua /sd/tests/bt.lua stop hexedit0
$ lua /sd/tests/bt.lua wait-no-window 'Untitled - Hex Editor'

# --- a file that doesn't exist yet
$ lua /sd/tests/bt.lua spawn hexedit1 /sys/wm/hexedit hx.bin
$ lua /sd/tests/bt.lua wait-window 'hx.bin - Hex Editor'
...
~ window \d+: client \d+, .* "hx.bin - Hex Editor"
...
$ lua /sd/tests/bt.lua stop hexedit1
$ lua /sd/tests/bt.lua wait-no-window 'hx.bin - Hex Editor'

# --- 1.1 MB: a box says so (checked by hand), then an Untitled window
$ lua /sd/tests/bt.lua spawn hexedit2 /sys/wm/hexedit big.bin
$ lua /sd/tests/bt.lua wait-window 'Untitled - Hex Editor'
...
~ window \d+: client \d+, .* "Untitled - Hex Editor"
...
$ lua /sd/tests/bt.lua stop hexedit2
$ lua /sd/tests/bt.lua wait-no-window 'Untitled - Hex Editor'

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

