# frotz (tasks 14.28c, 14.28d): the Z-machine player's window against the real window manager and
# card: usage (exit 2), a missing story and a version 6 story (exit 1, the message on stderr),
# no WM (exit 1), the window "Frotz - zork1" opens with nothing on stderr and nothing refused by
# the WM, then the card is back in terminal mode. Playing is by hand (the battery cannot type
# into a window; 14.28e: the picker's folder and index log): COVERAGE "Checks by hand". The model and the key, color and input-line logic
# are host-tested (test_zscreen_text, test_zmap).
% needs card
% timeout 90

$ frotz a b
usage: frotz [STORY|DIR]
? 2
$ frotz /nope.z5
...
~ frotz: can't open /nope.z5: .*
...
? 1
$ lua -e 'f = io.open("v6.z5", "wb") f:write("\6", string.rep("\0", 63)) f:close()'
$ frotz v6.z5
...
~ frotz: v6.z5: version 6 stories are not supported
...
? 1
$ frotz /sys/zcode/zork1.z3
...
~ frotz: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the window opens
$ lua /sd/tests/bt.lua spawn fz /sys/wm/frotz /sys/zcode/zork1.z3
$ lua /sd/tests/bt.lua wait-window 'Frotz - zork1'
...
~ window \d+: client \d+, .* "Frotz - zork1"
...
$ lua /sd/tests/bt.lua stop fz
$ lua /sd/tests/bt.lua wait-no-window 'Frotz - zork1'
$ grep -c . fz.err
0
? 1
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the picker: a folder with a bad index line lists its stories and logs the line
$ mkdir pk
$ cp /sys/zcode/905.z5 pk/a.z5
$ printf '# titles\na.z5 Alpha\nbroken\n' > pk/zcode.txt
$ lua /sd/tests/bt.lua spawn pk /sys/wm/frotz pk
$ lua /sd/tests/bt.lua wait-window Frotz
...
~ window \d+: client \d+, .* "Frotz"
...
$ lua /sd/tests/bt.lua stop pk
$ lua /sd/tests/bt.lua wait-no-window Frotz
$ cat pk.err
frotz: zcode.txt:3: no title after the file name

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
