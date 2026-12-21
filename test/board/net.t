# nc and host (task 8.4), on loopback: no Wi-Fi needed. A listener is started
# in the background and given a second to come up (nc -l has no ready signal,
# so the sleep 1 after each listener stays).
% timeout 40

# --- TCP, client to server (stdin EOF half-closes, the server ends)
$ nc -l 5000 > F < /dev/null & sleep 1; echo hello | nc 127.0.0.1 5000
~ \[\d+\]

$ lua /sd/tests/bt.lua wait-file F hello; cat F
hello

# --- TCP, server to client
$ echo reply | nc -l 5001 & sleep 1; nc 127.0.0.1 5001 < /dev/null
~ \[\d+\]
reply

# --- a bigger transfer
$ seq 1 12000 > BIG; nc -l 5002 > G < /dev/null & sleep 1; nc 127.0.0.1 5002 < BIG
~ \[\d+\]

$ lua /sd/tests/bt.lua wait-file G 12000; cmp BIG G
? 0

# --- IPv6
$ nc -6 -l 5005 > F6 < /dev/null & sleep 1; echo six | nc -6 ::1 5005
~ \[\d+\]

$ lua /sd/tests/bt.lua wait-file F6 six; cat F6
six

# --- UDP
$ nc -u -l -w 3 5003 > FU < /dev/null & sleep 1; echo hi | nc -u -w 1 127.0.0.1 5003
~ \[\d+\]

$ lua /sd/tests/bt.lua wait-file FU hi; cat FU
hi

# --- -z: port checks
$ nc -l -w 3 5004 < /dev/null & sleep 1; nc -z 127.0.0.1 5004
~ \[\d+\]
# the sleep outlasts the listener's -w 3 timeout
$ sleep 3; nc -z 127.0.0.1 5004
? 1
$ nc -l -w 4 5006 < /dev/null & sleep 1; nc -zv 127.0.0.1 5005-5006
~ \[\d+\]
nc: connect to 127.0.0.1 port 5005 (tcp) failed: Connection refused
~ Connection to 127\.0\.0\.1 port 5006 \[tcp\] succeeded!

# --- refused, and -v
$ nc 127.0.0.1 5999
nc: connect to 127.0.0.1 port 5999 (tcp) failed: Connection refused
? 1
$ nc -v -l -w 3 5007 < /dev/null & sleep 1; echo x | nc -v 127.0.0.1 5007
~ \[\d+\]
~ Listening on port 5007 \(tcp\)
~ Connection to 127\.0\.0\.1 port 5007 \[tcp\] succeeded!
~ Connection received on 127\.0\.0\.1 \d+
x

# --- usage
$ nc
usage: nc [-46uvz] [-w secs] host port[-port]
       nc -l [-46uv] [-w secs] port
? 2
$ nc -z -l 1
usage: nc [-46uvz] [-w secs] host port[-port]
       nc -l [-46uv] [-w secs] port
? 2
$ nc 127.0.0.1 0
usage: nc [-46uvz] [-w secs] host port[-port]
       nc -l [-46uv] [-w secs] port
? 2
$ nc 127.0.0.1 1-2
usage: nc [-46uvz] [-w secs] host port[-port]
       nc -l [-46uv] [-w secs] port
? 2

# --- names
$ nc nosuchhost.invalid 80
~ nc: nosuchhost\.invalid: .*
? 1
$ host nosuchhost.invalid
~ host: nosuchhost\.invalid: .*
? 1
$ host 127.0.0.1
127.0.0.1 has address 127.0.0.1
$ host ::1
::1 has IPv6 address ::1
$ host
usage: host name
? 2
