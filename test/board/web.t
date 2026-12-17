# Web browser (task 14.3h): `web` against the real window manager and card: usage and a bad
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
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- a one-shot server on loopback: logs the request line, answers with a small page
$ lua -e 'P=require("posix") f=P.open("srv.log","w") P.spawn({"/sys/sh/lua","-e",[[S=require("socket") s=S.bind("127.0.0.1",8099) s:settimeout(30) c=s:accept() print((c:receive())) io.stdout:flush() repeat h=c:receive() until h=="" or h==nil c:send("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\n\r\n<title>Ace test</title><h1>Hi</h1><p>text") c:close()]]},{stdout=f}) P.sleep(1)'

# --- the window shows the page's title, and goes with the program
$ lua -e 'P=require("posix") f=P.open("web.log","w") w=P.spawn({"/sys/wm/web","http://127.0.0.1:8099/page.html"},{stderr=f}) P.sleep(5) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Ace test - Web"
...
$ cat srv.log
GET /page.html HTTP/1.1
$ wc -c < web.log
~ \s*0
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- no address: a blank page, the window titled Web
$ lua -e 'P=require("posix") f=P.open("web2.log","w") w=P.spawn({"/sys/wm/web"},{stderr=f}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Blank page - Web"
...
$ wc -c < web2.log
~ \s*0

# --- cookies (14.3i): a persistent Set-Cookie is saved to /sd/etc/web/cookies.txt after the load
$ rm -f /sd/etc/web/cookies.txt
$ lua -e 'P=require("posix") f=P.open("srv2.log","w") P.spawn({"/sys/sh/lua","-e",[[S=require("socket") s=S.bind("127.0.0.1",8098) s:settimeout(30) c=s:accept() print((c:receive())) io.stdout:flush() repeat h=c:receive() until h=="" or h==nil c:send("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nSet-Cookie: acetest=yes; Max-Age=3600\r\n\r\n<title>Cookie</title><p>text") c:close()]]},{stdout=f}) P.sleep(1)'
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/web","http://127.0.0.1:8098/"}) P.sleep(5) P.kill(w,15) P.wait(w) P.sleep(1)'
$ grep -c acetest /sd/etc/web/cookies.txt
1
$ rm -f /sd/etc/web/cookies.txt

# --- a download (14.3i): a type web can't show asks where to save it (the file dialog opens)
$ lua -e 'P=require("posix") f=P.open("srv3.log","w") P.spawn({"/sys/sh/lua","-e",[[S=require("socket") s=S.bind("127.0.0.1",8097) s:settimeout(30) c=s:accept() print((c:receive())) io.stdout:flush() repeat h=c:receive() until h=="" or h==nil c:send("HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\n\r\nbytes") c:close()]]},{stdout=f}) P.sleep(1)'
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/web","http://127.0.0.1:8097/file.bin"}) P.sleep(5) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Save As".*
...
$ cat srv3.log
GET /file.bin HTTP/1.1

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
