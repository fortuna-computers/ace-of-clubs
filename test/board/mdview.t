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
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the window opens with the file's name, and goes with the program
$ lua -e 'P=require("posix") e=P.open("mdview.err","w") w=P.spawn({"/sys/wm/mdview", "page.md"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "page.md - Viewer"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the picture was found (no error line for it), the missing one was named
$ grep -c 'pic\|img.png' mdview.err
0
? 1
$ grep -c 'nope.png' mdview.err
1

# --- an HTML page (17.3d1): the window carries the page's <title>; its pictures are found
$ lua -e 'P=require("posix") e=P.open("mdview2.err","w") w=P.spawn({"/sys/wm/mdview", "/sys/demos/html/images.html"}, {stderr=e}) P.sleep(10) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Images - Viewer"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*
$ grep -c 'img.png\|img.gif\|img.jpg\|img.bmp\|wide.png' mdview2.err
0
? 1
$ grep -c 'nothing.png' mdview2.err
1

# --- an HTML page with form controls (17.3f): the window opens and the controls make no error
$ lua -e 'P=require("posix") e=P.open("mdview3.err","w") w=P.spawn({"/sys/wm/mdview", "/sys/demos/html/forms.html"}, {stderr=e}) P.sleep(8) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "HTML forms - Viewer"
...
$ wm list
~ client \d+ \(this wm list\): 0 windows.*
$ grep -c . mdview3.err
0
? 1

# --- a text theme (18.7.1d): `mdview.text_theme dark` opens the same window with nothing on stderr
$ config set mdview.text_theme dark
$ lua -e 'P=require("posix") e=P.open("mdview4.err","w") w=P.spawn({"/sys/wm/mdview", "page.md"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "page.md - Viewer"
...
$ config unset mdview.text_theme
$ grep -vc 'nope.png' mdview4.err
0
? 1

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1
$ ls /mq
init

# --- the card is in terminal mode again
$ /sd/tests/winsize
~ \d+ rows, \d+ columns
