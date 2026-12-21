# RSS reader window (task 17.14b): `rss` against the real window manager and card, with `nc -l`
# on loopback as the HTTP server (no Wi-Fi needed): usage (exit 2), no WM (exit 1), the first
# feed of $HOME/.rss-feeds fetched when the window opens (the request as received, the log line
# with its item count, the window's title); a refused port leaves the window up with an error
# line; nothing refused by the WM. The panes, selecting items, links, Add and Organize and the
# look, the read marks and Refresh All are by hand (COVERAGE "RSS reader").
% needs card
% timeout 90

$ rss a; echo $?
usage: rss
2
$ rss
...
~ rss: can't reach the window manager: .*
? 1

# A three-item feed served as an HTTP response; the body ends with the connection.
$ printf 'HTTP/1.1 200 OK\r\nContent-Type: application/rss+xml\r\nConnection: close\r\n\r\n<?xml version="1.0"?><rss version="2.0"><channel><title>Test feed</title><item><title>One</title><link>http://127.0.0.1:5301/1</link><pubDate>Sat, 19 Dec 2026 14:05:00 +0000</pubDate><description>First &lt;b&gt;item&lt;/b&gt;</description></item><item><title>Two</title></item><item><title>Three</title></item></channel></rss>' > RESP
$ mkdir -p /sd/tmp/rt
$ printf 'http://127.0.0.1:5301/feed.xml\tTest\n' > /sd/tmp/rt/.rss-feeds
$ HOME=/sd/tmp/rt

# --- the window manager, its log in a file
$ lua /sd/tests/bt.lua wm-start

# --- the first feed is fetched at start: the request, the log line, the window
# nc -l has no ready signal
$ nc -l 5301 < RESP > REQ & sleep 1; lua /sd/tests/bt.lua spawn rss /sys/wm/rss
...
$ lua /sd/tests/bt.lua wait-window 'RSS Reader'
...
~ window \d+: client \d+, .* "RSS Reader"
...
$ lua /sd/tests/bt.lua wait-file rss.err '3 items'
$ lua /sd/tests/bt.lua stop rss
$ lua /sd/tests/bt.lua wait-no-window 'RSS Reader'
$ head -1 REQ | tr -d '\r'
GET /feed.xml HTTP/1.1
$ cat rss.err
~ rss: GET http://127\.0\.0\.1:5301/feed\.xml: 3 items, \d+ bytes, \d+ ms

# --- a refused port: an error line, the window stays
$ printf 'http://127.0.0.1:5399/feed.xml\tNobody\n' > /sd/tmp/rt/.rss-feeds
$ lua /sd/tests/bt.lua spawn rss2 /sys/wm/rss
$ lua /sd/tests/bt.lua wait-window 'RSS Reader'
...
~ window \d+: client \d+, .* "RSS Reader"
...
$ lua /sd/tests/bt.lua wait-file rss2.err 'rss:'
$ lua /sd/tests/bt.lua stop rss2
$ lua /sd/tests/bt.lua wait-no-window 'RSS Reader'
$ cat rss2.err
~ rss: http://127\.0\.0\.1:5399/feed\.xml: .*

# --- no list file: the ROM's default feeds are copied (their fetch fails or not, as the Wi-Fi is)
$ mkdir -p /sd/tmp/rt2
$ rm -f /sd/tmp/rt2/.rss-feeds /sd/tmp/rt2/.rss-read
$ HOME=/sd/tmp/rt2
$ lua /sd/tests/bt.lua spawn rss3 /sys/wm/rss
$ lua /sd/tests/bt.lua wait-window 'RSS Reader'
...
$ lua /sd/tests/bt.lua stop rss3
$ lua /sd/tests/bt.lua wait-no-window 'RSS Reader'
$ cmp /sd/tmp/rt2/.rss-feeds /sys/etc/rss/feeds
? 0
# nothing was read: no read-state file
$ test -e /sd/tmp/rt2/.rss-read
? 1
$ HOME=/sd/tmp/rt

# --- the list file was not changed by reading
$ cat /sd/tmp/rt/.rss-feeds
http://127.0.0.1:5399/feed.xml	Nobody

# --- the WM refused nothing
$ lua /sd/tests/bt.lua wm-stop
$ grep -ci 'refused\|error' wm.log
0
? 1
$ HOME=/sd/home
$ ls /mq
init

# --- the card is in terminal mode again
$ /sd/tests/winsize
~ \d+ rows, \d+ columns
