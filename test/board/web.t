# Web browser (tasks 14.3h, 17.5c1, 17.5c2, 17.5d): `web` against the real window manager and card: usage and a bad
# address (exit 2), no WM (exit 1), then a page served on loopback by a one-shot Lua server:
# the server sees the request, the window's title is the page's <title>, it goes away with the
# program, nothing on its stderr, nothing refused by the WM. Links, Back/Forward, the history,
# Stop and the look are by hand (COVERAGE.md "Checks by hand"); the pure parts are host-tested.
% needs card
% timeout 90

$ web a b; echo $?
usage: web [URL]
2
$ web ftp://x.org; echo $?
~ web: can't open ftp://x.org: .*
2
$ web http://127.0.0.1:8099/page.html
...
~ web: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- a one-shot server on loopback: logs the request line, answers with a small page
# a one-shot server: a probe would use up its connection
$ lua -e 'P=require("posix") f=P.open("srv.log","w") P.spawn({"/sys/sh/lua","-e",[[S=require("socket") s=S.bind("127.0.0.1",8099) s:settimeout(30) c=s:accept() print((c:receive())) io.stdout:flush() repeat h=c:receive() print(h) until h=="" or h==nil io.stdout:flush() c:send("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nSet-Cookie: acetest=yes; Path=/; Expires=Fri, 01 Jan 2038 00:00:00 GMT\r\n\r\n<title>Ace test</title><h1>Hi</h1><p>text") c:close()]]},{stdout=f}) P.sleep(1)'

# --- no cookie file left from before (the jar is the card's)
$ rm -f /sd/etc/web/cookies.txt

# --- the window shows the page's title, and goes with the program
$ lua /sd/tests/bt.lua spawn web /sys/wm/web http://127.0.0.1:8099/page.html
$ lua /sd/tests/bt.lua wait-window 'Ace test - Web'
...
~ window \d+: client \d+, .* "Ace test - Web"
...
$ lua /sd/tests/bt.lua wait-file web.err 'web: timing'
$ lua /sd/tests/bt.lua stop web
$ lua /sd/tests/bt.lua wait-no-window 'Ace test - Web'
$ grep -c '^GET /page.html HTTP/1.1' srv.log
1
# 17.5c1: the request asks for gzip, and the page's timing line is on stderr
$ grep -ci '^Accept-Encoding: .*gzip' srv.log
1
$ grep -c '^web: timing http://127.0.0.1:8099/page.html connect=[0-9]*ms tls=[0-9]*ms first=[0-9]*ms body=[0-9]*ms (.* KB wire, .* KB) layout=[0-9]*ms$' web.err
1
$ grep -v "^web: timing\|^web: bookmarks: defaults" web.err | wc -l
~ \s*0
$ wm list
~ client \d+ \(this wm list\): 0 windows.*
# 17.5c2: the persistent cookie the server set is in the jar file
$ grep -c 'acetest.*yes' /sd/etc/web/cookies.txt
1
$ rm -f /sd/etc/web/cookies.txt

# 17.5d: a page with one picture; the server answers both requests on ONE connection (keep-alive
# works end to end), and the picture is shown: the second timing line says "1 ok"
$ lua /sd/tests/bt.lua spawn srv2 /sys/sh/lua /sd/tests/webserv.lua 8098 /sd/tests/img.gif
# webserv.lua takes one connection: a probe would use it up
$ sleep 1
$ lua /sd/tests/bt.lua spawn web3 /sys/wm/web http://127.0.0.1:8098/pics.html
$ lua /sd/tests/bt.lua -t 20 wait-file web3.err 'web: images'
$ lua /sd/tests/bt.lua stop web3
$ cat srv2.out
GET /pics.html HTTP/1.1
GET /p.gif HTTP/1.1
$ grep -c '^web: images http://127.0.0.1:8098/pics.html 1 ok, 0 failed, 0 cached in [0-9]*ms$' web3.err
1
$ grep -v '^web: ' web3.err | wc -l
~ \s*0

# an address that is a picture shows it, titled by its file name, from the one request
$ lua /sd/tests/bt.lua spawn srv4 /sys/sh/lua /sd/tests/webserv.lua 8097 /sd/tests/img.gif direct
# webserv.lua takes one connection: a probe would use it up
$ sleep 1
$ lua /sd/tests/bt.lua spawn web4 /sys/wm/web http://127.0.0.1:8097/photo.gif
$ lua /sd/tests/bt.lua -t 20 wait-file web4.err 'web: images'
$ lua /sd/tests/bt.lua wait-window 'photo.gif - Web'
...
~ window \d+: client \d+, .* "photo.gif - Web"
...
$ lua /sd/tests/bt.lua stop web4
$ cat srv4.out
GET /photo.gif HTTP/1.1
$ grep -c '^web: images http://127.0.0.1:8097/photo.gif 1 ok, 0 failed, 0 cached in [0-9]*ms$' web4.err
1
$ grep -v '^web: ' web4.err | wc -l
~ \s*0

# --- no address: a blank page, the window titled Web
$ lua /sd/tests/bt.lua spawn web2 /sys/wm/web
$ lua /sd/tests/bt.lua wait-window 'Blank page - Web'
...
~ window \d+: client \d+, .* "Blank page - Web"
...
$ lua /sd/tests/bt.lua wait-file web2.err 'bookmarks: defaults'
$ lua /sd/tests/bt.lua stop web2
$ lua /sd/tests/bt.lua wait-no-window 'Blank page - Web'
$ grep -vc "^web: bookmarks: defaults" web2.err; true
~ \s*0

# --- default bookmarks (17.5f): the ROM file is well formed (URL, title and description)
$ lua -e 'n=0 for l in io.lines("/sys/etc/web/bookmarks") do if l:match("^https?://[^\t]+\t[^\t]+\t[^\t]+$") then n=n+1 end end print(n)'
13
$ wc -l < /sys/etc/web/bookmarks
13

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
