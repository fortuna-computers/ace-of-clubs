# fetch (task 8.5), on loopback with nc as the server: no Wi-Fi needed.
# Each case writes a canned reply to R, starts "nc -l PORT < R > Q &" (Q is
# the request as received) and gives it a second to come up. Every body ends
# with a newline so the runner's end marker starts a line.
# The sleeps stay (16.65e3): nc -l has no ready signal, and a probe connection would
# use up its only one; the "sleep 1; head Q" ones give nc time to write Q after
# the client has gone (sh has no `wait`).
% timeout 30

# --- a plain GET to stdout
$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\nhello\n' > R
$ nc -l 8080 < R > Q & sleep 1; fetch http://127.0.0.1:8080/x
~ \[\d+\]
hello

$ sleep 1; head -1 Q; grep -c . Q; grep Host Q; grep Connection Q; grep User-Agent Q
GET /x HTTP/1.1
6
Host: 127.0.0.1:8080
Connection: close
User-Agent: fetch/1.0 (Ace of Clubs)

# no scheme, no path
$ nc -l 80 < R > Q & sleep 1; fetch 127.0.0.1
~ \[\d+\]
hello

$ sleep 1; head -1 Q; grep Host Q
GET / HTTP/1.1
Host: 127.0.0.1

# --- chunked, and until the server closes
$ printf 'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n' > R
$ printf '5\r\nhello\r\n2;x=1\r\n w\r\nB\r\norld abcde\n\r\n0\r\n\r\n' >> R
$ nc -l 8081 < R > Q & sleep 1; fetch http://127.0.0.1:8081/
~ \[\d+\]
hello world abcde

$ printf 'HTTP/1.0 200 OK\r\n\r\nuntil close\n' > R
$ nc -l 8082 < R > Q & sleep 1; fetch http://127.0.0.1:8082/
~ \[\d+\]
until close

# --- -o, -O and a 64 KB body
$ lua -e 'for i = 1, 2048 do io.write(string.format("%031d\n", i)) end' > B
$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 65536\r\n\r\n' > R; cat B >> R
$ nc -l 8083 < R > Q & sleep 1; fetch -o F http://127.0.0.1:8083/big.bin
~ \[\d+\]
~ .*64\.0K / 64\.0K  100%.*

$ cmp B F
$ nc -l 8084 < R > Q & sleep 1; fetch -sO http://127.0.0.1:8084/dir/big.bin?x=1
~ \[\d+\]

$ cmp B big.bin
$ rm F big.bin
$ fetch -O http://127.0.0.1:8084/
fetch: no file name in URL
? 1
$ fetch -O http://127.0.0.1:8084/dir/
fetch: no file name in URL
? 1

# --- -i, -I and -v
$ printf 'HTTP/1.1 200 OK\r\nX-Test: yes\r\nContent-Length: 6\r\n\r\nhello\n' > R
$ nc -l 8085 < R > Q & sleep 1; fetch -i http://127.0.0.1:8085/
~ \[\d+\]
HTTP/1.1 200 OK
X-Test: yes
Content-Length: 6

hello

$ printf 'HTTP/1.1 200 OK\r\nX-Test: yes\r\nContent-Length: 6\r\n\r\n' > R
$ nc -l 8086 < R > Q & sleep 1; fetch -I http://127.0.0.1:8086/
~ \[\d+\]
HTTP/1.1 200 OK
X-Test: yes
Content-Length: 6
~ \s*

$ sleep 1; head -1 Q
HEAD / HTTP/1.1

$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\nhello\n' > R
$ nc -l 8087 < R > Q & sleep 1; fetch -v http://127.0.0.1:8087/p
~ \[\d+\]
~ \* Connected to 127\.0\.0\.1 \(127\.0\.0\.1\) port 8087
> GET /p HTTP/1.1
> Host: 127.0.0.1:8087
> User-Agent: fetch/1.0 (Ace of Clubs)
> Accept: */*
> Connection: close
~ > 
< HTTP/1.1 200 OK
< Content-Length: 6
~ < 
hello

# --- -d, -X, -H
$ nc -l 8088 < R > Q & sleep 1; fetch -d a=1 -d b=2 http://127.0.0.1:8088/post
~ \[\d+\]
hello

$ sleep 1; head -1 Q; grep Content Q; tail -1 Q
POST /post HTTP/1.1
Content-Length: 7
Content-Type: application/x-www-form-urlencoded
a=1&b=2

$ printf 'from a file' > D
$ nc -l 8089 < R > Q & sleep 1
~ \[\d+\]
$ fetch -X PUT -d @D -H 'X-Test: 1' -H 'User-Agent: t' -H Accept: 127.0.0.1:8089
hello

$ sleep 1; head -1 Q; grep -c Accept Q; grep -i 'user-agent\|x-test' Q; tail -1 Q
PUT / HTTP/1.1
0
X-Test: 1
User-Agent: t
from a file

$ nc -l 8090 < R > Q & sleep 1; echo stdin body | fetch -d @- http://127.0.0.1:8090/
~ \[\d+\]
hello

$ sleep 1; tail -1 Q
stdin body

# --- -f
$ printf 'HTTP/1.1 404 Not Found\r\nContent-Length: 5\r\n\r\nnope\n' > R
$ nc -l 8091 < R > Q & sleep 1; fetch -f http://127.0.0.1:8091/gone
~ \[\d+\]
fetch: http://127.0.0.1:8091/gone: HTTP 404 Not Found
? 1

$ nc -l 8092 < R > Q & sleep 1; fetch http://127.0.0.1:8092/gone
~ \[\d+\]
nope

$ nc -l 8093 < R > Q & sleep 1; fetch -fs -o G http://127.0.0.1:8093/gone
~ \[\d+\]
? 1

$ ls G
~ ls: .*G.*
? 1

# --- -L
$ printf 'HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:8095/b\r\nContent-Length: 4\r\n\r\nold\n' > R
$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nnew\n' > R2
$ nc -l 8094 < R > Q & nc -l 8095 < R2 > Q2 & sleep 1; fetch -L http://127.0.0.1:8094/a
~ \[\d+\]
~ \[\d+\]
new

$ sleep 1; head -1 Q; head -1 Q2
GET /a HTTP/1.1
GET /b HTTP/1.1

$ nc -l 8096 < R > Q & sleep 1; fetch http://127.0.0.1:8096/a
~ \[\d+\]
old

# a 303 turns a POST into a GET; -i shows both responses' headers
$ printf 'HTTP/1.1 303 See Other\r\nLocation: http://127.0.0.1:8102/c\r\nContent-Length: 0\r\n\r\n' > R
$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nnew\n' > R2
$ nc -l 8101 < R > Q & nc -l 8102 < R2 > Q2 & sleep 1; fetch -L -i -d x=1 http://127.0.0.1:8101/a
~ \[\d+\]
~ \[\d+\]
HTTP/1.1 303 See Other
Location: http://127.0.0.1:8102/c
Content-Length: 0

HTTP/1.1 200 OK
Content-Length: 4

new

$ sleep 1; head -1 Q; head -1 Q2
POST /a HTTP/1.1
GET /c HTTP/1.1

# a loop of redirects stops
$ printf 'HTTP/1.1 302 Found\r\nLocation: /\r\nContent-Length: 0\r\n\r\n' > R
$ fetch -L http://127.0.0.1:5999/
fetch: connect to 127.0.0.1 port 5999 failed: Connection refused
? 1

# --- truncated bodies
$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 20\r\n\r\npartial\n' > R
$ nc -l 8098 < R > Q & sleep 1; fetch http://127.0.0.1:8098/
~ \[\d+\]
partial
fetch: connection closed early (got 8 of 20 bytes)
? 1

# --- errors and usage
$ fetch ftp://x/
fetch: ftp: unsupported scheme
? 1
$ fetch http://u:p@x/
~ fetch: .*credentials in URLs are not supported
? 1
$ fetch http://127.0.0.1:99999/
fetch: http://127.0.0.1:99999/: bad URL
? 1
$ fetch http://127.0.0.1:5999/
fetch: connect to 127.0.0.1 port 5999 failed: Connection refused
? 1
$ fetch -s http://127.0.0.1:5999/
? 1
$ fetch nosuchhost.invalid
~ fetch: nosuchhost\.invalid: .*
? 1
$ fetch
usage: fetch [-fiIksvL] [-o file | -O] [-d data] [-X method] [-H header]...
             [--cacert file] url
? 2
$ fetch -o a -O u
usage: fetch [-fiIksvL] [-o file | -O] [-d data] [-X method] [-H header]...
             [--cacert file] url
? 2
$ fetch -z u
usage: fetch [-fiIksvL] [-o file | -O] [-d data] [-X method] [-H header]...
             [--cacert file] url
? 2
$ fetch -H nocolon u
usage: fetch [-fiIksvL] [-o file | -O] [-d data] [-X method] [-H header]...
             [--cacert file] url
? 2

# a server that is not HTTP
$ printf 'hello there\r\n\r\n' > R
$ nc -l 8099 < R > Q & sleep 1; fetch http://127.0.0.1:8099/
~ \[\d+\]
fetch: bad response from 127.0.0.1: bad status line
? 1

# a write error: the output file in a directory that does not exist
$ printf 'HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\nhello\n' > R
$ nc -l 8100 < R > Q & sleep 1; fetch -o nodir/F http://127.0.0.1:8100/
~ \[\d+\]
~ fetch: nodir/F: .*
? 1
