# Gemini browser window (task 17.19c1): `gemini` against the real window manager and card.
# Usage (exit 2), a bad URL (exit 2), no WM (exit 1); with the WM: a refused loopback port
# leaves the window up (titled "Gemini") with the error on stderr, and the WM refused nothing.
# Pages, status codes, links, Back/Forward, Stop and the look need a TLS server: by hand
# (COVERAGE "Checks by hand"); the library's handshakes are test_gemini.py's.
% needs card
% timeout 90

$ gemini a b; echo $?
usage: gemini [URL]
2
$ gemini -x; echo $?
usage: gemini [URL]
2
$ gemini http://example.org/
gemini: http://example.org/: not a gemini URL
usage: gemini [URL]
? 2
$ gemini gemini://127.0.0.1:0/
gemini: gemini://127.0.0.1:0/: bad port
usage: gemini [URL]
? 2
$ gemini gemini://127.0.0.1:5999/
...
~ gemini: can't reach the window manager: .*
? 1

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- a refused port: an error line, the window stays
$ mkdir -p /sd/tmp/gw
$ HOME=/sd/tmp/gw
$ lua -e 'P=require("posix") e=P.open("gm.err","w") w=P.spawn({"/sys/wm/gemini", "gemini://127.0.0.1:5999/x"}, {stderr=e}) P.sleep(3) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Gemini"
...
$ cat gm.err
~ gemini: gemini://127\.0\.0\.1:5999/x: 127\.0\.0\.1: .*
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- a host name with no scheme is a Gemini address
$ lua -e 'P=require("posix") e=P.open("gm2.err","w") w=P.spawn({"/sys/wm/gemini", "127.0.0.1:5999"}, {stderr=e}) P.sleep(3) P.kill(w,15) P.wait(w) P.sleep(1)'
$ cat gm2.err
~ gemini: gemini://127\.0\.0\.1:5999/: 127\.0\.0\.1: .*

# --- without HOME the window starts and says so
$ HOME=
$ lua -e 'P=require("posix") e=P.open("gm3.err","w") w=P.spawn({"/sys/wm/gemini", "gemini://127.0.0.1:5999/"}, {stderr=e}) P.sleep(3) P.kill(w,15) P.wait(w) P.sleep(1)'
$ grep -c 'HOME is not set' gm3.err
1
$ HOME=/sd/home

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
