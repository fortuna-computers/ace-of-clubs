# Window manager (tasks 9.0.3, 9.1.1, 9.1.2, 9.1.3, 9.2.9, 9.2.12a, 9.2.13): wmtest starts /sys/wm/wm itself (its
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
# hand). The clipboard: `wm clip` and `uitest clip`.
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
init

# --- wm -s runs (its log lines come first), answers wm list, ends on kill
$ lua -e 'P = require("posix") w = P.spawn({"/sys/wm/wm", "-s"}) P.sleep(3) l = P.spawn({"/sys/wm/wm", "list"}) r = select(2, P.wait(l)) P.sleep(0.5) print("list", r) P.kill(w, 9) print("wm", select(2, P.wait(w)))'
...
~ client \d+ \(this wm list\): 0 windows.*
...
list	0
wm	137
$ ls /mq
init

# --- the clipboard (task 9.2.13): `wm clip` against a WM whose log goes to a
# file; set from words and stdin, clear, a 64 KB round trip, 64 KB + 1 and
# invalid UTF-8 refused (the clipboard kept), `uitest clip` (ui_clip_*)
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true
$ wm clip | wc -c
~ \s*0
$ wm clip set hello world
$ wm clip; echo
hello world
$ printf 'a\nb\n' | wm clip set
$ wm clip | wc -l
~ \s*2
$ wm clip clear
$ wm clip | wc -c
~ \s*0
$ lua -e 'f = string.rep("0123456789abcde\n", 4096) io.open("f", "w"):write(f) io.open("g", "w"):write(f, "x")'
$ wm clip set < f
$ wm clip | cmp - f
$ wm clip set < g
wm clip: stdin: File too large
? 1
$ printf '\377' | wm clip set
wm clip: set: Illegal byte sequence
? 1
$ wm clip | wc -c
~ \s*65536
$ /sys/tests/uitest clip
ok
$ wm clip | wc -c
~ \s*0
$ wm clip paste
usage: wm clip [set [WORDS...] | clear]
? 2
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -c 'CLIP_SET of 1 bytes refused: Illegal byte sequence' wm.log
1
$ ls /mq
init
