# Usenet newsreader (task 17.20c): `usenet` against the real window manager and card. No real
# server: with no [usenet] server the Options dialog opens and the status line says so (every
# status line is also on stderr); with a server on a refused port the window stays up and the
# error is on its status line; with no subscribed group the line says how to subscribe. Groups,
# the thread tree, articles and the Subscribe dialog (a menu item) are by hand (COVERAGE "Checks
# by hand").
% needs card
% timeout 90

$ usenet
...
~ usenet: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start
$ HOME=/sd/tmp/bt
$ rm -f .usenet-password .usenet-signature .newsrc .newsrc.tmp

# --- no [usenet] server: the Options dialog opens over the window; Cancel is by hand
$ config unset usenet.server; echo ok
ok
$ lua /sd/tests/bt.lua spawn u1 /sys/wm/usenet
$ lua /sd/tests/bt.lua wait-window 'Usenet options'
...
~ window \d+: client \d+, .* "Usenet"
~ window \d+: client \d+, .* "Usenet options"
...
$ lua /sd/tests/bt.lua wait-file u1.err 'No server set up'
$ lua /sd/tests/bt.lua stop u1
$ lua /sd/tests/bt.lua wait-no-window 'Usenet options'
$ cat u1.err
usenet: No server set up: Usenet > Options...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- a server on a refused port and a subscribed group: the window stays, the error is the status line
$ config set usenet.server 127.0.0.1:5399
$ printf 'comp.test: 1-5\n' > .newsrc
$ lua /sd/tests/bt.lua spawn u2 /sys/wm/usenet
$ lua /sd/tests/bt.lua wait-window Usenet
...
~ window \d+: client \d+, .* "Usenet"
...
$ lua /sd/tests/bt.lua wait-file u2.err '127.0.0.1'
$ lua /sd/tests/bt.lua stop u2
$ lua /sd/tests/bt.lua wait-no-window Usenet
$ cat u2.err
usenet: Connecting...
~ usenet: 127\.0\.0\.1: .*
$ cat .newsrc
comp.test: 1-5
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- no subscribed group: a line says what to do
$ rm -f .newsrc
$ lua /sd/tests/bt.lua spawn u3 /sys/wm/usenet
$ lua /sd/tests/bt.lua wait-window Usenet
...
~ window \d+: client \d+, .* "Usenet"
...
$ lua /sd/tests/bt.lua wait-file u3.err 'No groups'
$ lua /sd/tests/bt.lua stop u3
$ lua /sd/tests/bt.lua wait-no-window Usenet
$ cat u3.err
usenet: No groups: Usenet > Subscribe...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- clean up
$ config unset usenet.server
$ lua /sd/tests/bt.lua wm-stop
