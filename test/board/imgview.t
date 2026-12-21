# Image Viewer (task 9.26): `imgview` against the real window manager and card: usage
# (exit 2), no WM (exit 1), a window per picture format with its title in `wm list`
# and no error on stderr, nothing refused by the WM, then the card back in terminal
# mode. The look, resize, Next/Previous, dithering and Edit are by hand.
% needs card
% timeout 90

$ imgview a b; echo $?
usage: imgview [file]
2
$ imgview /sd/tests/img.png
...
~ imgview: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- each format opens: the title names the file, nothing on stderr
$ lua /sd/tests/bt.lua spawn imgview0 /sys/wm/imgview /sd/tests/img.png
$ lua /sd/tests/bt.lua wait-window 'img.png - Image Viewer'
...
~ window \d+: client \d+, .* "img.png - Image Viewer"
...
$ lua /sd/tests/bt.lua stop imgview0
$ lua /sd/tests/bt.lua wait-no-window 'img.png - Image Viewer'
$ lua /sd/tests/bt.lua spawn imgview1 /sys/wm/imgview /sd/tests/img.jpg
$ lua /sd/tests/bt.lua wait-window 'img.jpg - Image Viewer'
...
~ window \d+: client \d+, .* "img.jpg - Image Viewer"
...
$ lua /sd/tests/bt.lua stop imgview1
$ lua /sd/tests/bt.lua wait-no-window 'img.jpg - Image Viewer'
$ lua /sd/tests/bt.lua spawn imgview2 /sys/wm/imgview /sd/tests/img.gif
$ lua /sd/tests/bt.lua wait-window 'img.gif - Image Viewer'
...
~ window \d+: client \d+, .* "img.gif - Image Viewer"
...
$ lua /sd/tests/bt.lua stop imgview2
$ lua /sd/tests/bt.lua wait-no-window 'img.gif - Image Viewer'
$ lua /sd/tests/bt.lua spawn imgview3 /sys/wm/imgview /sd/tests/img.bmp
$ lua /sd/tests/bt.lua wait-window 'img.bmp - Image Viewer'
...
~ window \d+: client \d+, .* "img.bmp - Image Viewer"
...
$ lua /sd/tests/bt.lua stop imgview3
$ lua /sd/tests/bt.lua wait-no-window 'img.bmp - Image Viewer'
$ lua /sd/tests/bt.lua spawn imgview4 /sys/wm/imgview /sd/tests/big.jpg
$ lua /sd/tests/bt.lua wait-window 'big.jpg - Image Viewer'
...
~ window \d+: client \d+, .* "big.jpg - Image Viewer"
...
$ lua /sd/tests/bt.lua stop imgview4
$ lua /sd/tests/bt.lua wait-no-window 'big.jpg - Image Viewer'
$ cat imgview0.err imgview1.err imgview2.err imgview3.err imgview4.err | grep -c 'imgview'
0
? 1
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
