# FTP window (task 17.2c1): `ftpwin` against the real window manager and card and the test
# server /sd/tests/ftpserv.lua on loopback: usage (exit 2), no WM (exit 1), the window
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

# a helper: `lua h.lua a` starts ftpwin on the good server, `b` on a refused port, `c` on the
# second server (short lines only: the card's traffic garbles long typed ones); its pid is in
# NAME.pid, so `bt.lua stop NAME` stops it
$ echo 'P=require"posix" a=arg U={a="ftp://127.0.0.1:5401/sub/",b="ftp://127.0.0.1:5498/",c="ftp://127.0.0.1:5402/sub/"}' > h.lua
$ echo 'if U[a[1]] then w=P.spawn({"/sys/wm/ftpwin",U[a[1]]},{stderr=P.open(a[1]..".log","w")}) io.open(a[1]..".pid","w"):write(w) end' >> h.lua

$ mkdir ftproot ftproot/sub
$ echo hello > ftproot/sub/a.txt
$ echo x > ftproot/sub/b.txt

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- connect and list a folder named in the URL
# ftpserv -once serves one connection: a probe would use it up
$ lua /sd/tests/ftpserv.lua 5401 ftproot -once > LOG & sleep 2
~ \[\d+\]
$ lua h.lua a
$ lua /sd/tests/bt.lua wait-window '127.0.0.1 - FTP'
...
~ window \d+: client \d+, (\d|1[0-4]),\d+ 624x\d+.* "127.0.0.1 - FTP"
...

# --- the window goes with the program; then the log, the server's LOG and the config
$ lua /sd/tests/bt.lua wait-file a.log 'LIST /sub'
$ lua /sd/tests/bt.lua wait-file LOG MLSD
$ lua /sd/tests/bt.lua stop a
$ lua /sd/tests/bt.lua wait-no-window '127.0.0.1 - FTP'
$ cat a.log
ftpwin: LIST /sub: 2 entries
$ grep -c 'MLSD /sub' LOG
1
$ config get ftp.host
127.0.0.1

# --- a refused port: the error is logged and the window stays
$ lua h.lua b
$ lua /sd/tests/bt.lua wait-window FTP
...
~ window \d+: client \d+, .* "FTP"
...
$ lua /sd/tests/bt.lua wait-file b.log CONNECT
$ lua /sd/tests/bt.lua stop b
$ lua /sd/tests/bt.lua wait-no-window FTP
$ grep -c 'CONNECT 127.0.0.1: ' b.log
1

# --- bookmarks: HOME holds a good line, a line without a tab and a bad URL; the window starts
# and lists the folder (the menu and its picks are by hand)
$ printf 'ftp://127.0.0.1:5402/sub/\tgood\nno tab here\nhttp://bad\tbad\n' > .ftp-bookmarks
# ftpserv -once serves one connection: a probe would use it up
$ lua /sd/tests/ftpserv.lua 5402 ftproot -once > LOG2 & sleep 2
~ \[\d+\]
$ HOME=/sd/tmp/bt
$ lua h.lua c
$ lua /sd/tests/bt.lua wait-window '127.0.0.1 - FTP'
...
~ window \d+: client \d+, .* "127.0.0.1 - FTP"
...
$ lua /sd/tests/bt.lua wait-file c.log 'LIST /sub'
$ lua /sd/tests/bt.lua stop c
$ lua /sd/tests/bt.lua wait-no-window '127.0.0.1 - FTP'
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
$ HOME=/sd/tmp/bt/emptyhome
$ lua /sd/tests/bt.lua spawn d /sys/wm/ftpwin
$ lua /sd/tests/bt.lua wait-file d.err 'bookmarks: defaults'
$ lua /sd/tests/bt.lua stop d
$ grep -c 'bookmarks: defaults from /sys/etc/ftp/bookmarks' d.err
1
$ ls -a emptyhome | grep -c ftp-bookmarks
0
? 1

# --- the WM refused nothing
$ lua /sd/tests/bt.lua wm-stop
$ grep -ci 'refused\|error' wm.log
0
? 1

# --- the card is in terminal mode again
$ /sd/tests/winsize
~ \d+ rows, \d+ columns
