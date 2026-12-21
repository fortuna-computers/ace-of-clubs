# IDE (tasks 9.5e2, 9.5e3): `ide [folder]` against the real window manager and card:
# usage (exit 2), a missing folder and a file (exit 1), no WM (exit 1), the
# window opening on a project folder with its title in `wm list` and nothing
# on its stderr (the tree read the folder), going away with the program, then
# the card back in terminal mode. The tree, tabs, editing, saving and the
# right-click menu are by hand (COVERAGE.md "Checks by hand").
% needs card
% timeout 60

$ ide a b; echo $?
usage: ide [folder]
2
$ ide nothere; echo $?
~ ide: nothere: .*
1
$ mkdir -p idetest/sub
$ echo 'print("hi")' > idetest/main.lua
$ echo 'return 1' > idetest/sub/a.lua
$ echo x > idetest/.hidden
$ ide idetest/main.lua; echo $?
ide: idetest/main.lua: Not a directory
1
$ ide idetest
...
~ ide: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the window opens on the folder, and goes with the program
$ lua /sd/tests/bt.lua spawn ide /sys/wm/ide idetest/
$ lua /sd/tests/bt.lua wait-window 'idetest - IDE'
...
~ window \d+: client \d+, .* "idetest - IDE"
...
$ lua /sd/tests/bt.lua stop ide
$ lua /sd/tests/bt.lua wait-no-window 'idetest - IDE'
$ wc -c < ide.err
~ \s*0
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- a folder given with ".." is folded: same project title (16.26b)
$ lua /sd/tests/bt.lua spawn ide1b /sys/wm/ide idetest/sub/..
$ lua /sd/tests/bt.lua wait-window 'idetest - IDE'
...
~ window \d+: client \d+, .* "idetest - IDE"
...
$ lua /sd/tests/bt.lua stop ide1b
$ lua /sd/tests/bt.lua wait-no-window 'idetest - IDE'

# --- no argument: the start pane (title IDE); a folder opened, the recent list
$ lua /sd/tests/bt.lua spawn ide2 /sys/wm/ide
$ lua /sd/tests/bt.lua wait-window IDE
...
~ window \d+: client \d+, .* "IDE"
...
$ lua /sd/tests/bt.lua stop ide2
$ lua /sd/tests/bt.lua wait-no-window IDE
$ lua /sd/tests/bt.lua spawn ide3 /sys/wm/ide idetest
$ lua /sd/tests/bt.lua wait-window 'idetest - IDE'
...
~ window \d+: client \d+, .* "idetest - IDE"
...
$ lua /sd/tests/bt.lua stop ide3
$ lua /sd/tests/bt.lua wait-no-window 'idetest - IDE'
$ wc -c < ide2.err
~ \s*0
$ wc -c < ide3.err
~ \s*0
$ config | grep recent1
~ .*recent1.*idetest

# --- a bad [ide] value: the IDE still starts, and the warning on stderr names the key
$ config set ide.tab_width 99
$ lua /sd/tests/bt.lua spawn ide4 /sys/wm/ide idetest
$ lua /sd/tests/bt.lua wait-window 'idetest - IDE'
...
~ window \d+: client \d+, .* "idetest - IDE"
...
$ lua /sd/tests/bt.lua stop ide4
$ lua /sd/tests/bt.lua wait-no-window 'idetest - IDE'
$ cat ide4.err
~ ide: \[ide\] tab_width = 99: .*
$ config unset ide.tab_width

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
