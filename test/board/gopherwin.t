# Gopher browser window (task 17.1d): `gopherwin` against the real window
# manager and card, with `nc -l` on loopback as the server (no Wi-Fi needed):
# usage (exit 2), no WM (exit 1), a menu fetched and its URL in the window's
# title, the request as received, the log line; a refused port leaves the
# window up with an error line; nothing refused by the WM. A `.gopher-bookmarks` with bad lines loads and is left unchanged. Links, Back/Forward,
# Stop, the toolbar, the Bookmarks menu and the look are by hand (COVERAGE).
% needs card
% timeout 90

$ gopherwin a b; echo $?
usage: gopherwin [URL]
2
$ gopherwin http://example.org/
gopherwin: http://example.org/: not a gopher URL
usage: gopherwin [URL]
? 2
$ gopherwin gopher://127.0.0.1:5300/1/dir
...
~ gopherwin: can't reach the window manager: .*
? 1

$ printf 'iWelcome\t\terror.host\t1\r\n1Dir\t/d\t127.0.0.1\t5300\r\n0About\t/a.txt\t127.0.0.1\t5300\r\n.\r\n' > MENU

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- a menu: the title names its URL, the server got the selector
$ nc -l 5300 < MENU > REQ & sleep 1; lua -e 'P=require("posix") e=P.open("gw.err","w") w=P.spawn({"/sys/wm/gopherwin", "gopher://127.0.0.1:5300/1/dir"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "127\.0\.0\.1:5300/1/dir - Gopher"
...
$ od -An -tx1 REQ | tr -d '\n' | tr -s ' '
~ \s*2f 64 69 72 0*d 0*a\s*
$ grep -v "bookmarks: defaults" gw.err
~ gopherwin: gopher://127\.0\.0\.1:5300/1/dir: \d+ bytes

# --- a refused port: an error line, the window stays
$ lua -e 'P=require("posix") e=P.open("gw2.err","w") w=P.spawn({"/sys/wm/gopherwin", "gopher://127.0.0.1:5399/1/x"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Gopher"
...
$ grep -v "bookmarks: defaults" gw2.err
~ gopherwin: gopher://127\.0\.0\.1:5399/1/x: 127\.0\.0\.1: .*
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- bookmarks (17.1f): HOME holds a good line, a line without a tab and a bad URL; the window
# starts, shows its page and leaves the file as it was (the menu and its picks are by hand)
$ printf 'gopher://127.0.0.1:5300/1/dir\tgood\nno tab here\nhttp://bad\tbad\n' > .gopher-bookmarks
$ HOME=/sd/tmp/bt
$ nc -l 5300 < MENU > REQ & sleep 1; lua -e 'P=require("posix") e=P.open("gw3.err","w") w=P.spawn({"/sys/wm/gopherwin", "gopher://127.0.0.1:5300/1/dir"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "127\.0\.0\.1:5300/1/dir - Gopher"
...
$ grep -v "bookmarks: defaults" gw3.err
~ gopherwin: gopher://127\.0\.0\.1:5300/1/dir: \d+ bytes
$ cat .gopher-bookmarks
gopher://127.0.0.1:5300/1/dir	good
no tab here
http://bad	bad
$ HOME=/sd/home

# --- default bookmarks (17.18b): the ROM file is well formed; with an empty HOME the window loads it,
# logs that, and writes nothing
$ lua -e 'n=0 for l in io.lines("/sys/etc/gopher/bookmarks") do if l:match("^gopher://[^\t]+\t[^\t]+\t[^\t]+$") then n=n+1 end end print(n)'
12
$ wc -l < /sys/etc/gopher/bookmarks
12
$ mkdir -p /sd/tmp/bt2
$ HOME=/sd/tmp/bt2
$ nc -l 5300 < MENU > REQ & sleep 1; lua -e 'P=require("posix") e=P.open("gw6.err","w") w=P.spawn({"/sys/wm/gopherwin", "gopher://127.0.0.1:5300/1/dir"}, {stderr=e}) P.sleep(3) P.kill(w,15) P.wait(w) P.sleep(1)'
...
$ grep -c 'bookmarks: defaults from /sys/etc/gopher/bookmarks' gw6.err
1
$ ls -a /sd/tmp/bt2 | grep gopher-bookmarks; echo $?
1
$ HOME=/sd/home

# --- an image item (17.1g): shown in the window, converted from the bytes fetched
$ nc -l 5300 < /sd/tests/img.png > REQ & sleep 1; lua -e 'P=require("posix") e=P.open("gw4.err","w") w=P.spawn({"/sys/wm/gopherwin", "gopher://127.0.0.1:5300/I/img.png"}, {stderr=e}) P.sleep(3) P.kill(w,15) P.wait(w) P.sleep(1)'
...
$ grep -v "bookmarks: defaults" gw4.err
~ gopherwin: gopher://127\.0\.0\.1:5300/I/img\.png: \d+ bytes
gopherwin: image 64x48 -> 64x48
$ od -An -tx1 REQ | tr -d '\n' | tr -s ' '
~ \s*2f 69 6d 67 2e 70 6e 67 0*d 0*a\s*
# --- a text file served as an image: a message, the window stays
$ nc -l 5300 < MENU > REQ & sleep 1; lua -e 'P=require("posix") e=P.open("gw5.err","w") w=P.spawn({"/sys/wm/gopherwin", "gopher://127.0.0.1:5300/I/not.png"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "127\.0\.0\.1:5300/I/not\.png - Gopher"
...
$ grep -v "bookmarks: defaults" gw5.err
~ gopherwin: gopher://127\.0\.0\.1:5300/I/not\.png: \d+ bytes
gopherwin: image: not an image this viewer reads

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
