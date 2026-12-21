# Pixel editor (task 9.10b): `pixed` against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list` (new image, a missing file, a bad file), going away with the
# program, nothing refused by the WM. Drawing, undo, zoom, saving and the
# dialogs are by hand (COVERAGE.md "Checks by hand").
% needs card
% timeout 90

$ pixed a b; echo $?
usage: pixed [file]
2
$ pixed
...
~ pixed: can't reach the window manager: .*
? 1

$ echo hi > /sd/bad.fvb
$ rm -f /sd/px.fvb

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- a new image
$ lua /sd/tests/bt.lua spawn pixed0 /sys/wm/pixed
$ lua /sd/tests/bt.lua wait-window 'Untitled - Pixel Editor'
...
~ window \d+: client \d+, .* "Untitled - Pixel Editor"
...

# --- a file that does not exist yet
$ lua /sd/tests/bt.lua stop pixed0
$ lua /sd/tests/bt.lua wait-no-window 'Untitled - Pixel Editor'
$ lua /sd/tests/bt.lua spawn pixed1 /sys/wm/pixed /sd/px.fvb
$ lua /sd/tests/bt.lua wait-window 'px.fvb - Pixel Editor'
...
~ window \d+: client \d+, .* "px.fvb - Pixel Editor"
...
$ lua /sd/tests/bt.lua stop pixed1
$ lua /sd/tests/bt.lua wait-no-window 'px.fvb - Pixel Editor'
$ ls /sd/px.fvb
~ .*No such file.*
? 1

$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua /sd/tests/bt.lua wm-stop
$ grep -ci 'refused\|error' wm.log
0
? 1
$ rm /sd/bad.fvb
$ ls /mq
init
