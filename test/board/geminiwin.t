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
$ lua /sd/tests/bt.lua wm-start

# --- a refused port: an error line, the window stays
$ mkdir -p /sd/tmp/gw
$ HOME=/sd/tmp/gw
$ lua /sd/tests/bt.lua spawn gm /sys/wm/gemini gemini://127.0.0.1:5999/x
$ lua /sd/tests/bt.lua wait-window Gemini
...
~ window \d+: client \d+, .* "Gemini"
...
$ lua /sd/tests/bt.lua stop gm
$ lua /sd/tests/bt.lua wait-no-window Gemini
$ grep -v "bookmarks: defaults" gm.err
~ gemini: gemini://127\.0\.0\.1:5999/x: 127\.0\.0\.1: .*
$ wm list
~ client \d+ \(this wm list\): 0 windows.*

# --- a host name with no scheme is a Gemini address
$ lua /sd/tests/bt.lua spawn gm2 /sys/wm/gemini 127.0.0.1:5999
$ lua /sd/tests/bt.lua wait-file gm2.err 'gemini: gemini://127.0.0.1:5999/'
$ lua /sd/tests/bt.lua stop gm2
$ grep -v "bookmarks: defaults" gm2.err
~ gemini: gemini://127\.0\.0\.1:5999/: 127\.0\.0\.1: .*

# --- the ten default bookmarks come from the ROM and nothing is written
$ lua -e 'n=0 for l in io.lines("/sys/etc/gemini/bookmarks") do if l:match("^gemini://[^\t]+\t[^\t]+\t[^\t]+$") then n=n+1 end end print(n)'
10
$ wc -l < /sys/etc/gemini/bookmarks
10
$ grep -c 'bookmarks: defaults from /sys/etc/gemini/bookmarks' gm.err
1
$ ls -a /sd/tmp/gw | grep gemini-bookmarks; echo $?
1

# --- without HOME the window starts and says so
$ HOME=
$ lua /sd/tests/bt.lua spawn gm3 /sys/wm/gemini gemini://127.0.0.1:5999/
$ lua /sd/tests/bt.lua wait-file gm3.err 'HOME is not set'
$ lua /sd/tests/bt.lua stop gm3
$ grep -c 'HOME is not set' gm3.err
1
$ HOME=/sd/home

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
