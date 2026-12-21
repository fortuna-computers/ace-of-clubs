# The games (task 9.4e): each game against the real window manager and card:
# usage (exit 2), no WM (exit 1), the window opening with its title in `wm list`,
# going away with the program, nothing refused by the WM. Playing (rules, sound,
# pausing, high scores) is by hand.
% needs card
% timeout 90

$ /sys/games/snake x; echo $?
usage: snake
2
$ /sys/games/drop x; echo $?
usage: drop
2
$ /sys/games/lander x; echo $?
usage: lander
2
$ /sys/games/swarm x; echo $?
usage: swarm
2
$ /sys/games/solitaire x; echo $?
usage: solitaire [-3] [-s seed]
2
$ /sys/games/solitaire -s; echo $?
usage: solitaire [-3] [-s seed]
2
$ /sys/games/snake
~ snake: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- Snake opens its window, and the window goes with the program
$ lua /sd/tests/bt.lua spawn games0 /sys/games/snake
$ lua /sd/tests/bt.lua wait-window-prefix Snake
...
~ window \d+: client \d+, .* "Snake.*"
...
$ lua /sd/tests/bt.lua stop games0
$ lua /sd/tests/bt.lua wait-no-window-prefix Snake
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Drop the same
$ lua /sd/tests/bt.lua spawn games1 /sys/games/drop
$ lua /sd/tests/bt.lua wait-window-prefix Drop
...
~ window \d+: client \d+, .* "Drop.*"
...
$ lua /sd/tests/bt.lua stop games1
$ lua /sd/tests/bt.lua wait-no-window-prefix Drop
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Lander the same
$ lua /sd/tests/bt.lua spawn games2 /sys/games/lander
$ lua /sd/tests/bt.lua wait-window-prefix Lander
...
~ window \d+: client \d+, .* "Lander.*"
...
$ lua /sd/tests/bt.lua stop games2
$ lua /sd/tests/bt.lua wait-no-window-prefix Lander
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Swarm the same
$ lua /sd/tests/bt.lua spawn games3 /sys/games/swarm
$ lua /sd/tests/bt.lua wait-window-prefix Swarm
...
~ window \d+: client \d+, .* "Swarm.*"
...
$ lua /sd/tests/bt.lua stop games3
$ lua /sd/tests/bt.lua wait-no-window-prefix Swarm
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- Solitaire the same, with a fixed deal
$ lua /sd/tests/bt.lua spawn games4 /sys/games/solitaire -3 -s 1
$ lua /sd/tests/bt.lua wait-window-prefix Solitaire
...
~ window \d+: client \d+, .* "Solitaire.*"
...
$ lua /sd/tests/bt.lua stop games4
$ lua /sd/tests/bt.lua wait-no-window-prefix Solitaire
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
