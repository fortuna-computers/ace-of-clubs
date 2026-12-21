# Wikipedia window (task 17.15c): `wiki` against the real window manager and card.
# Usage (exit 2), no WM (exit 1); with the WM: the window opens, titled "Wikipedia", and the WM
# refused nothing. Search, articles, links and Back need the network and the card's screen:
# by hand (COVERAGE "Checks by hand"); the API readers and the link rules are host-tested.
% needs card
% timeout 90

$ wiki -x; echo $?
usage: wiki [TITLE]
2
$ wiki
...
~ wiki: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the window opens with the hint and stays up
$ lua /sd/tests/bt.lua spawn wk /sys/wm/wiki
$ lua /sd/tests/bt.lua wait-window Wikipedia
...
~ window \d+: client \d+, .* "Wikipedia"
...
# the log must stay empty: nothing says the window is done, so a short sleep
$ sleep 1
$ lua /sd/tests/bt.lua stop wk
$ lua /sd/tests/bt.lua wait-no-window Wikipedia
$ cat wk.err | wc -l
0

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
