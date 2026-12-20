# Guardian news window (task 17.16b): `news` against the real window manager and card, with
# `nc -l` on loopback as the API (NEWS_API_URL; no Wi-Fi needed): usage (exit 2), no WM (exit 1),
# the first request when the window opens (the request line with the key and the page size, the
# log line without the key, the window's title); a refused port leaves the window up with an
# error line; nothing refused by the WM. The panes, sections, More..., search, the key message
# box, the article and the look are by hand (COVERAGE "Guardian news").
% needs card
% timeout 90

$ news a; echo $?
usage: news
2
$ news
...
~ news: can't reach the window manager: .*
? 1

# The default key is the shared test key.
$ config get news.api_key
test

# A two-headline list as an HTTP response; the body ends with the connection.
$ printf 'HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n' > RESP
$ printf '{"response":{"status":"ok","currentPage":1,"pages":3,"results":[' >> RESP
$ printf '{"id":"world/a","webTitle":"First headline","webUrl":"https://www.theguardian.com/world/a",' >> RESP
$ printf '"webPublicationDate":"2026-12-19T10:00:00Z","sectionName":"World news"},' >> RESP
$ printf '{"id":"world/b","webTitle":"Second","webUrl":"https://www.theguardian.com/world/b"}]}}' >> RESP

# --- the window manager, its log in a file
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true

# --- the first list is fetched at start: the request, the log line, the window
$ nc -l 5302 < RESP > REQ & sleep 1; lua -e 'P=require("posix") P.setenv("NEWS_API_URL", "http://127.0.0.1:5302") e=P.open("news.err","w") w=P.spawn({"/sys/wm/news"}, {stderr=e}) P.sleep(5) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "News"
...
$ head -1 REQ | tr -d '\r' | cut -c1-12
GET /search?
$ head -1 REQ | grep -c 'api-key=test'
1
$ head -1 REQ | grep -c 'page-size=30'
1
$ cat news.err
~ news: GET /search\?[^ ]*: 200, \d+ bytes, \d+ ms
$ grep -c 'api-key' news.err
0
? 1

# --- a refused port: an error line, the window stays
$ lua -e 'P=require("posix") P.setenv("NEWS_API_URL", "http://127.0.0.1:5399") e=P.open("news2.err","w") w=P.spawn({"/sys/wm/news"}, {stderr=e}) P.sleep(5) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "News"
...
$ cat news2.err
~ news: /search\?[^ ]*: .*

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
