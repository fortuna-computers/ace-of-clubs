# Gopher browser window (task 17.1d): `gopherwin` against the real window
# manager and card, with `nc -l` on loopback as the server (no Wi-Fi needed):
# usage (exit 2), no WM (exit 1), a menu fetched and its URL in the window's
# title, the request as received, the log line; a refused port leaves the
# window up with an error line; nothing refused by the WM. Links, Back/Forward,
# Stop, the toolbar and the look are by hand (COVERAGE).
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
$ cat gw.err
~ gopherwin: gopher://127\.0\.0\.1:5300/1/dir: \d+ bytes

# --- a refused port: an error line, the window stays
$ lua -e 'P=require("posix") e=P.open("gw2.err","w") w=P.spawn({"/sys/wm/gopherwin", "gopher://127.0.0.1:5399/1/x"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Gopher"
...
$ cat gw2.err
~ gopherwin: gopher://127\.0\.0\.1:5399/1/x: 127\.0\.0\.1: .*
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
