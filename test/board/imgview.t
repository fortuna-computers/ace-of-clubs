# Image Viewer (task 9.26): `imgview` against the real window manager and card: usage
# (exit 2), no WM (exit 1), a window per picture format with its title in `wm list`
# and no error on stderr, nothing refused by the WM, then the card back in terminal
# mode. The look, resize, Next/Previous, dithering and Edit are by hand.
% needs card
% timeout 90

$ imgview a b; echo $?
usage: imgview [file]
2
$ imgview /sys/tests/img.png
...
~ imgview: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- each format opens: the title names the file, nothing on stderr
$ lua -e 'P=require("posix") e=P.open("iv.err","w") w=P.spawn({"/sys/wm/imgview", "/sys/tests/img.png"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "img.png - Image Viewer"
...
$ lua -e 'P=require("posix") e=P.open("iv.err","a") w=P.spawn({"/sys/wm/imgview", "/sys/tests/img.jpg"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "img.jpg - Image Viewer"
...
$ lua -e 'P=require("posix") e=P.open("iv.err","a") w=P.spawn({"/sys/wm/imgview", "/sys/tests/img.gif"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "img.gif - Image Viewer"
...
$ lua -e 'P=require("posix") e=P.open("iv.err","a") w=P.spawn({"/sys/wm/imgview", "/sys/tests/img.bmp"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "img.bmp - Image Viewer"
...
$ lua -e 'P=require("posix") e=P.open("iv.err","a") w=P.spawn({"/sys/wm/imgview", "/sys/tests/big.jpg"}, {stderr=e}) P.sleep(5) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "big.jpg - Image Viewer"
...
$ grep -c 'imgview' iv.err
0
? 1
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1
$ ls /mq
init

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
