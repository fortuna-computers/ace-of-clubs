# Window manager (tasks 9.0.3, 9.1.1, 9.1.2, 9.1.3, 9.2.9, 9.2.12a): wmtest starts /sys/wm itself (its
# log in a file, since sh has no 2>) and checks connecting, windows, drawing
# batches, ownership, slots, uploads, cleanup after a killed, half-done or
# hung client, `wm list`, popups, menus (MENU_SET and its refusals), popup
# menus (MENU_POPUP: replaced, refused, closed with their window), the
# bar's strip, window states (WINDOW_STATE: maximize, minimize, restore,
# the focus after a minimize, refusals, fixed windows), modal dialogs
# (centered over the owner, focused instead of it, `wm list`'s owner,
# refusals, minimized and restored with the owner, destroyed with it), `wm reload` (a bad theme value logged), a v1 client refused,
# the window budget, and clients after the WM is killed. Then sh's screen
# is back. `wm -s` (a session started by init: no Quit GUI) runs and
# answers `wm list`; the Start menu, the clock and Wi-Fi need a mouse (by
# hand).
% needs card
% timeout 90

$ wm list
wm: can't reach the window manager: No such file or directory
? 1
$ wm reload
wm: can't reach the window manager: No such file or directory
? 1
$ /sys/tests/wmtest
...
~ wmtest: \d+ passed, 0 failed

# --- the card is in terminal mode again: it answers the size request
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
$ ls /mq

# --- wm -s runs (its log lines come first), answers wm list, ends on kill
$ lua -e 'P = require("posix") w = P.spawn({"/sys/wm", "-s"}) P.sleep(3) l = P.spawn({"/sys/wm", "list"}) print("list", select(2, P.wait(l))) P.kill(w, 9) print("wm", select(2, P.wait(w)))'
...
~ client \d+ \(this wm list\): 0 windows.*
...
list	0
wm	137
$ ls /mq
