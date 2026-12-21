# httpd (tasks 8.6b2, 8.6b3), on loopback with fetch. The LAN filter can't be tried on
# loopback (host tests cover it). A browser on the LAN: by hand (COVERAGE).
# "Basic OnB3" is the base64 of ":pw" (any user, password pw).
% timeout 30

# --- usage and setup errors
$ httpd -x
usage: httpd [-p PORT]
? 2
$ httpd -p 0
usage: httpd [-p PORT]
? 2
$ config unset remote.password; httpd -p 8080
httpd: no password set (config set remote.password ...)
? 1
$ config set remote.password pw

# --- a folder with known files
$ rm -rf /sd/tmp/bt-httpd
$ mkdir -p /sd/tmp/bt-httpd/sub; echo hello > /sd/tmp/bt-httpd/a.txt; echo x > '/sd/tmp/bt-httpd/sp ace.txt'
$ lua -e 'for i = 1, 2048 do io.write(string.format("%031d\n", i)) end' > /sd/tmp/bt-httpd/big.bin

# --- start
$ lua -e 'P=require("posix") f=P.open("/sd/tmp/bt-httpd/LOG","w") pid=P.spawn({"/sys/sh/httpd","-p","8080"},{stderr=f}) io.open("/sd/tmp/bt-httpd/PID","w"):write(pid):close()'
$ lua /sd/tests/bt.lua wait-file /sd/tmp/bt-httpd/LOG listening; cat /sd/tmp/bt-httpd/LOG
httpd: listening on port 8080

# --- GET a file, HEAD
$ fetch -s -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/a.txt
hello
$ fetch -s -H 'Authorization: Basic OnB3' -o /sd/tmp/bt-httpd/F http://127.0.0.1:8080/sd/tmp/bt-httpd/big.bin; cmp /sd/tmp/bt-httpd/big.bin /sd/tmp/bt-httpd/F
$ fetch -s -I -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/big.bin | grep -i 'content-\|^HTTP'
HTTP/1.1 200 OK
Content-Length: 65536
Content-Type: application/octet-stream
$ fetch -s -i -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/sp%20ace.txt | grep -i 'type\|^x'
Content-Type: text/plain; charset=utf-8
x

# --- auth: missing at once, wrong after 2 s
$ fetch -s -i http://127.0.0.1:8080/sd/tmp/bt-httpd/a.txt | grep -i '^HTTP\|www-auth'
HTTP/1.1 401 Unauthorized
WWW-Authenticate: Basic realm="Ace of Clubs"
$ lua -e 'P=require("posix") s,n=P.clock_gettime() os.execute("fetch -s -i -H \"Authorization: Basic dTpwWA==\" http://127.0.0.1:8080/sd/ | head -1") t,m=P.clock_gettime() print((t-s)+(m-n)/1e9 >= 1.9)'
HTTP/1.1 401 Unauthorized
true

# --- folders
$ fetch -s -i -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd | grep '^HTTP\|^Location'
HTTP/1.1 301 Moved Permanently
Location: /sd/tmp/bt-httpd/
$ fetch -s -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/ | grep -c 'href="a.txt">a.txt<\|href="sub/">sub/<\|href="sp%20ace.txt"\|<title>/sd/tmp/bt-httpd/</title>'
4
$ fetch -s -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/ | grep -c 'href="sd/"\|href="sys/"'
2
$ fetch -s -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/ | grep -c 'Parent folder'
0
? 1

# --- errors
$ fetch -s -i -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/nosuch | grep '^HTTP\|^404'
HTTP/1.1 404 Not Found
404 Not Found: /sd/tmp/bt-httpd/nosuch
$ fetch -s -i -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/a.txt/ | head -1
HTTP/1.1 404 Not Found
$ fetch -s -i -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/../sys | head -1
HTTP/1.1 400 Bad Request
$ fetch -s -i -X PUT -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/new | grep '^HTTP\|^201'
HTTP/1.1 201 Created
201 Created: /sd/tmp/bt-httpd/new
$ fetch -s -i -X OPTIONS -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/ | grep '^HTTP\|^Allow'
HTTP/1.1 405 Method Not Allowed
Allow: GET, HEAD, PUT, DELETE, MKCOL, MOVE

# --- PUT: create (201), replace (204), refused
$ fetch -s -i -X PUT -d @/sd/tmp/bt-httpd/big.bin -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/up.bin | head -1
HTTP/1.1 201 Created
$ cmp /sd/tmp/bt-httpd/big.bin /sd/tmp/bt-httpd/up.bin
$ fetch -s -i -X PUT -d @/sd/tmp/bt-httpd/a.txt -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/up.bin | grep -c '^HTTP/1.1 204 No Content\|^Content-Length'
1
$ cmp /sd/tmp/bt-httpd/a.txt /sd/tmp/bt-httpd/up.bin

# --- PUT never overwrites a user's PATH.part (16.23)
$ echo mine > /sd/tmp/bt-httpd/keep.part
$ fetch -s -i -X PUT -d @/sd/tmp/bt-httpd/a.txt -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/keep | head -1
HTTP/1.1 201 Created
$ cat /sd/tmp/bt-httpd/keep.part /sd/tmp/bt-httpd/keep
mine
hello
$ ls /sd/tmp/bt-httpd | grep -c 'keep\.1\.part'
0
? 1
$ rm /sd/tmp/bt-httpd/keep.part

# --- uploaded programs and #! scripts become executable (16.7c)
$ fetch -s -i -X PUT -d @/sys/sh/echo -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/upecho | head -1
HTTP/1.1 201 Created
$ fetch -s -i -X PUT -d @/sd/tmp/bt-httpd/a.txt -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/up.txt | head -1
HTTP/1.1 201 Created
$ ls -l /sd/tmp/bt-httpd/upecho /sd/tmp/bt-httpd/up.txt
~ -rw-r--r-- .* /sd/tmp/bt-httpd/up.txt
~ -rwxr-xr-x .* /sd/tmp/bt-httpd/upecho
$ /sd/tmp/bt-httpd/upecho ran
ran
$ printf '#!/sys/sh/lua\nprint("script")\n' > /sd/tmp/bt-httpd/s.src
$ fetch -s -i -X PUT -d @/sd/tmp/bt-httpd/s.src -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/ups.lua | head -1
HTTP/1.1 201 Created
$ /sd/tmp/bt-httpd/ups.lua
script
$ fetch -s -i -X PUT -d x -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sys/x | grep '^HTTP\|^403'
HTTP/1.1 403 Forbidden
403 Forbidden: /sys is read-only
$ fetch -s -i -X PUT -d x -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/nosuch/x | grep '^HTTP\|^409'
HTTP/1.1 409 Conflict
409 Conflict: /sd/tmp/bt-httpd/nosuch: no such folder
$ fetch -s -i -X PUT -d x -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/sub | grep '^409'
409 Conflict: /sd/tmp/bt-httpd/sub: is a folder
$ fetch -s -i -X PUT -d x http://127.0.0.1:8080/sd/tmp/bt-httpd/noauth.txt | head -1
HTTP/1.1 401 Unauthorized
$ ls /sd/tmp/bt-httpd | grep -c noauth
0
? 1

# --- MKCOL
$ fetch -s -i -X MKCOL -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/newdir | head -1
HTTP/1.1 201 Created
$ fetch -s -i -X MKCOL -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/newdir | grep '^HTTP\|^405'
HTTP/1.1 405 Method Not Allowed
405 Method Not Allowed: /sd/tmp/bt-httpd/newdir: exists
$ fetch -s -i -X MKCOL -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/nosuch/d | head -1
HTTP/1.1 409 Conflict

# --- MOVE
$ fetch -s -i -X MOVE -H 'Authorization: Basic OnB3' -H 'Destination: /sd/tmp/bt-httpd/newdir/moved.bin' http://127.0.0.1:8080/sd/tmp/bt-httpd/up.bin | head -1
HTTP/1.1 201 Created
$ cmp /sd/tmp/bt-httpd/a.txt /sd/tmp/bt-httpd/newdir/moved.bin
$ fetch -s -i -X MOVE -H 'Authorization: Basic OnB3' -H 'Destination: /sd/tmp/bt-httpd/newdir/moved.bin' http://127.0.0.1:8080/sd/tmp/bt-httpd/a.txt | grep '^HTTP\|^412'
HTTP/1.1 412 Precondition Failed
412 Precondition Failed: /sd/tmp/bt-httpd/newdir/moved.bin: exists
$ fetch -s -i -X MOVE -H 'Authorization: Basic OnB3' -H 'Destination: http://127.0.0.1:8080/sd/tmp/bt-httpd/newdir/inner' http://127.0.0.1:8080/sd/tmp/bt-httpd/newdir/ | head -1
HTTP/1.1 409 Conflict
$ fetch -s -i -X MOVE -H 'Authorization: Basic OnB3' -H 'Destination: /sd/tmp/bt-httpd/NEWDIR/inner' http://127.0.0.1:8080/sd/tmp/bt-httpd/newdir | grep '^409'
409 Conflict: /sd/tmp/bt-httpd/NEWDIR/inner: a folder can't move into itself
$ ls /sd/tmp/bt-httpd/newdir
moved.bin
$ fetch -s -i -X MOVE -H 'Authorization: Basic OnB3' -H 'Destination: http://127.0.0.1:8080/sd/tmp/bt-httpd/sp%20ace2.txt' http://127.0.0.1:8080/sd/tmp/bt-httpd/sp%20ace.txt | head -1
HTTP/1.1 201 Created
$ cat '/sd/tmp/bt-httpd/sp ace2.txt'
x
$ fetch -s -i -X MOVE -H 'Authorization: Basic OnB3' -H 'Destination: /sys/x' http://127.0.0.1:8080/sd/tmp/bt-httpd/a.txt | head -1
HTTP/1.1 403 Forbidden
$ fetch -s -i -X MOVE -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/a.txt | head -1
HTTP/1.1 400 Bad Request

# --- DELETE: a tree three levels deep, missing, /sd
$ mkdir -p /sd/tmp/bt-httpd/del/d1/d2; echo 1 > /sd/tmp/bt-httpd/del/f1; echo 2 > /sd/tmp/bt-httpd/del/d1/f2; echo 3 > /sd/tmp/bt-httpd/del/d1/d2/f3
$ fetch -s -i -X DELETE -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/del/ | head -1
HTTP/1.1 204 No Content
$ ls /sd/tmp/bt-httpd | grep -c del
0
? 1
$ mkdir -p /sd/tmp/bt-httpd/deep/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d/d
$ fetch -s -i -X DELETE -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/deep | head -1
HTTP/1.1 204 No Content
$ fetch -s -i -X DELETE -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/del | head -1
HTTP/1.1 404 Not Found
$ fetch -s -i -X DELETE -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd | grep '^403'
403 Forbidden: /sd can't be deleted or moved

# --- the page: its script and body attributes
$ fetch -s -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/ | grep -c 'data-writable="1"'
1
$ fetch -s -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sd/tmp/bt-httpd/ | grep -c "httpd's page script (8.6b4)"
1
$ fetch -s -H 'Authorization: Basic OnB3' http://127.0.0.1:8080/sys/ | grep -c 'data-writable="0"'
1

# --- an upload cut short: the old file stays, no .part
$ lua -e 'io.open("/sd/tmp/bt-httpd/R","w"):write("PUT /sd/tmp/bt-httpd/a.txt HTTP/1.1\r\nAuthorization: Basic OnB3\r\nContent-Length: 1000\r\n\r\n0123456789"):close()'
$ nc -w 5 127.0.0.1 8080 < /sd/tmp/bt-httpd/R
$ cat /sd/tmp/bt-httpd/a.txt
hello
$ ls /sd/tmp/bt-httpd | grep -c part
0
? 1

# --- a request head not complete 10 s after connecting: closed (16.23)
# the 12 s idle connection is the server's timeout under test
$ lua -e 'io.write("GET /sd HTTP/1.1\r\n") io.flush() require("posix").sleep(12)' | nc -w 15 127.0.0.1 8080
$ grep -c 'request head not complete in 10 s, closed' /sd/tmp/bt-httpd/LOG
1

# --- the log, then stop
$ grep -c 'httpd: 127\.0\.0\.1: GET /sd/tmp/bt-httpd/a\.txt 200' /sd/tmp/bt-httpd/LOG
1
$ grep -c 'GET /sd/tmp/bt-httpd/a\.txt 401\|PUT /sd/tmp/bt-httpd/new 201 (0 bytes)\|GET /sd/tmp/bt-httpd/nosuch 404' /sd/tmp/bt-httpd/LOG
3
$ grep -c 'PUT /sd/tmp/bt-httpd/up\.bin 201 (65536 bytes)\|PUT /sd/tmp/bt-httpd/a\.txt cut short (990 bytes missing)' /sd/tmp/bt-httpd/LOG
2
$ lua -e 'P=require("posix") P.kill(tonumber(io.open("/sd/tmp/bt-httpd/PID"):read("a")),15) P.sleep(1)'
$ rm -r /sd/tmp/bt-httpd
