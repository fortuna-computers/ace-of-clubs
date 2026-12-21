# Markdown viewer (task 9.11): `mdview` against the real window manager and
# card: usage (exit 2), no WM (exit 1), the window opening with its title in
# `wm list`, going away with the program, nothing refused by the WM, then the
# card back in terminal mode. Links, Edit, Open, Reload and the look are by hand.
% needs card
% timeout 60

$ mdview a b; echo $?
usage: mdview [file]
2
$ mdview page.md
...
~ mdview: can't reach the window manager: .*
? 1

$ lua -e 'io.open("page.md", "w"):write("# Hello\n\nSome *text* and a [link](#hello).\n\n![pic](/sd/tests/img.png)\n\n![gone](nope.png)\n"):close()'

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the window opens with the file's name, and goes with the program
$ lua /sd/tests/bt.lua spawn mdview /sys/wm/mdview page.md
$ lua /sd/tests/bt.lua wait-window 'page.md - Viewer'
...
~ window \d+: client \d+, .* "page.md - Viewer"
...
$ lua /sd/tests/bt.lua wait-file mdview.err 'nope.png'
$ lua /sd/tests/bt.lua stop mdview
$ lua /sd/tests/bt.lua wait-no-window 'page.md - Viewer'
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the picture was found (no error line for it), the missing one was named
$ grep -c 'pic\|img.png' mdview.err
0
? 1
$ grep -c 'nope.png' mdview.err
1

# --- an HTML page (17.3d1): the window carries the page's <title>; its pictures are found
$ lua /sd/tests/bt.lua spawn mdview2 /sys/wm/mdview /sys/demos/html/images.html
$ lua /sd/tests/bt.lua wait-window 'Images - Viewer'
...
~ window \d+: client \d+, .* "Images - Viewer"
...
$ lua /sd/tests/bt.lua wait-file mdview2.err 'nothing.png'
$ lua /sd/tests/bt.lua stop mdview2
$ lua /sd/tests/bt.lua wait-no-window 'Images - Viewer'
$ wm list
~ client \d+ \(this wm list\): 0 windows.*
$ grep -c 'img.png\|img.gif\|img.jpg\|img.bmp\|wide.png' mdview2.err
0
? 1
$ grep -c 'nothing.png' mdview2.err
1

# --- an HTML page with form controls (17.3f): the window opens and the controls make no error
$ lua /sd/tests/bt.lua spawn mdview3 /sys/wm/mdview /sys/demos/html/forms.html
$ lua /sd/tests/bt.lua wait-window 'HTML forms - Viewer'
...
~ window \d+: client \d+, .* "HTML forms - Viewer"
...
# the log must stay empty: nothing says the window is done, so a short sleep
$ sleep 1
$ lua /sd/tests/bt.lua stop mdview3
$ lua /sd/tests/bt.lua wait-no-window 'HTML forms - Viewer'
$ wm list
~ client \d+ \(this wm list\): 0 windows.*
$ grep -c . mdview3.err
0
? 1

# --- a text theme (18.7.1d): `mdview.text_theme dark` opens the same window with nothing on stderr
$ config set mdview.text_theme dark
$ lua /sd/tests/bt.lua spawn mdview4 /sys/wm/mdview page.md
$ lua /sd/tests/bt.lua wait-window 'page.md - Viewer'
...
~ window \d+: client \d+, .* "page.md - Viewer"
...
# the log must stay empty: nothing says the window is done, so a short sleep
$ sleep 1
$ lua /sd/tests/bt.lua stop mdview4
$ lua /sd/tests/bt.lua wait-no-window 'page.md - Viewer'
$ config unset mdview.text_theme
$ grep -vc 'nope.png' mdview4.err
0
? 1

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
