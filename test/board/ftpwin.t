# FTP window (task 17.2c1): `ftpwin` against the real window manager and card and the test
# server /sys/tests/ftpserv.lua on loopback: usage (exit 2), no WM (exit 1), the window
# opening with "127.0.0.1 - FTP" in `wm list` once connected, the listing in the log and in
# the server's LOG, the remembered host, a refused port (error in the log, window stays).
# Bookmarks: only that a file with bad lines loads. The look of the panes, resizing the split, the dialog, Stop and real servers are by hand.
% needs card
% timeout 90

$ ftpwin a b; echo $?
usage: ftpwin [ftp://[user[:password]@]host[:port][/path]]
2
$ ftpwin http://x/; echo $?
ftpwin: bad URL: http://x/
usage: ftpwin [ftp://[user[:password]@]host[:port][/path]]
2
$ ftpwin ftp://127.0.0.1:5499/
...
~ ftpwin: can't reach the window manager: .*
? 1

# a helper: `lua h.lua a` starts ftpwin on the good server, `b` on a refused port, `x NAME` stops
# it (short lines only: the card's traffic garbles long typed ones)
$ echo 'P=require"posix" a=arg U={a="ftp://127.0.0.1:5401/sub/",b="ftp://127.0.0.1:5498/",c="ftp://127.0.0.1:5402/sub/"}' > h.lua
$ echo 'if U[a[1]] then w=P.spawn({"/sys/wm/ftpwin",U[a[1]]},{stderr=P.open(a[1]..".log","w")}) io.open(a[1]..".pid","w"):write(w) end' >> h.lua
$ echo 'if a[1]=="x" then w=tonumber(io.open(a[2]..".pid"):read"a") P.kill(w,15) pcall(P.wait,w) P.sleep(1) end' >> h.lua

$ mkdir ftproot ftproot/sub
$ echo hello > ftproot/sub/a.txt
$ echo x > ftproot/sub/b.txt

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- connect and list a folder named in the URL
$ lua /sys/tests/ftpserv.lua 5401 ftproot -once > LOG & sleep 2
~ \[\d+\]
$ lua h.lua a
$ sleep 5; wm list
...
~ window \d+: client \d+, .* "127.0.0.1 - FTP"
...

# --- the window goes with the program; then the log, the server's LOG and the config
$ lua h.lua x a
$ wm list
~ client \d+ \(this wm list\): 0 windows.*
$ cat a.log
ftpwin: LIST /sub: 2 entries
$ grep -c 'MLSD /sub' LOG
1
$ config get ftp.host
127.0.0.1

# --- a refused port: the error is logged and the window stays
$ lua h.lua b
$ sleep 3; wm list
...
~ window \d+: client \d+, .* "FTP"
...
$ lua h.lua x b
$ grep -c 'CONNECT 127.0.0.1: ' b.log
1

# --- bookmarks: HOME holds a good line, a line without a tab and a bad URL; the window starts
# and lists the folder (the menu and its picks are by hand)
$ printf 'ftp://127.0.0.1:5402/sub/\tgood\nno tab here\nhttp://bad\tbad\n' > .ftp-bookmarks
$ lua /sys/tests/ftpserv.lua 5402 ftproot -once > LOG2 & sleep 2
~ \[\d+\]
$ export HOME=$PWD
$ lua h.lua c
$ sleep 5; wm list
...
~ window \d+: client \d+, .* "127.0.0.1 - FTP"
...
$ lua h.lua x c
$ cat c.log
ftpwin: LIST /sub: 2 entries
$ cat .ftp-bookmarks
ftp://127.0.0.1:5402/sub/	good
no tab here
http://bad	bad

# --- default bookmarks (17.18c): the ROM file is well formed; with an empty HOME the window loads it,
# logs that, and writes nothing
$ echo 'n=0 for l in io.lines("/sys/etc/ftp/bookmarks") do' > n.lua
$ echo 'if l:match("^ftp://[^\t]+\t[^\t]+\t[^\t]+$") then n=n+1 end end print(n)' >> n.lua
$ lua n.lua
11
$ wc -l < /sys/etc/ftp/bookmarks
11
$ mkdir -p emptyhome
$ HOME=$PWD/emptyhome
$ echo 'P=require"posix" w=P.spawn({"/sys/wm/ftpwin"},{stderr=P.open("d.log","w")}) P.sleep(3) P.kill(w,15) pcall(P.wait,w) P.sleep(1)' > d.lua
$ lua d.lua
$ grep -c 'bookmarks: defaults from /sys/etc/ftp/bookmarks' d.log
1
$ ls -a emptyhome | grep -c ftp-bookmarks
0
? 1

# --- the WM refused nothing
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true
$ grep -ci 'refused\|error' wm.log
0
? 1

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
