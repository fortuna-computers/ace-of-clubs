# Message queues (task 6.3): mqtest, the mq command, the /mq directory, a
# blocked receiver killed, and Lua's posix.mq_*.
% timeout 30

$ /sd/tests/mqtest
...
~ mqtest: \d+ passed, 0 failed

# --- /mq is listed in / and holds the names of the queues that exist
$ ls / | grep mq
mq
$ ls /mq
init
$ mq send /nobody hi
mq: /nobody: no one holds it: No such file or directory
? 1

# --- a queue lives while someone holds it: here the background receiver
$ mq recv -c 2 /bt > got & lua /sd/tests/bt.lua wait-file /mq/bt
~ \[\d+\]
$ ls /mq
bt
init
$ mq info /bt
/bt: 0 of 10 messages waiting, up to 1024 bytes each
$ mq send /bt hello queue; echo line two | mq send /bt; lua /sd/tests/bt.lua wait-file got 'line two'
$ cat got
hello queue
line two
$ ls /mq
init

# --- sizes asked at creation, a message too big, a timeout
$ mq recv -m 2 -s 8 /small > got & lua /sd/tests/bt.lua wait-file /mq/small; mq send /small 123456789; echo $?; mq send /small 12345678; lua /sd/tests/bt.lua wait-file got 12345678
~ \[\d+\]
mq: /small: message over 8 bytes
1
$ cat got
12345678
$ mq recv -t 1 /bt
mq: /bt: timed out
? 1

# --- a receiver blocked forever ends on kill, and its queue goes with it
# the 0.5 s is how long the receiver gets to create its queue
$ lua -e 'P = require("posix") pid = P.spawn({"/sys/sh/mq", "recv", "/stuck"}) P.sleep(0.5) print(P.stat("/mq/stuck") ~= nil) P.kill(pid, 15) print(P.wait(pid)) print(P.stat("/mq/stuck"))'
true
~ \d+\s+143
~ nil\t.*No such file or directory\t\d+

# --- Lua's posix.mq_*
$ lua -e 'P = require("posix") q = assert(P.mq_open("/lua", "rwcx", 4, 32)) assert(P.mq_send(q, "hi")) a = P.mq_getattr(q) print(a.maxmsg, a.msgsize, a.curmsgs, a.nonblock) print(P.mq_receive(q)) print(P.mq_receive(q, 0.2)) print(P.mq_unlink("/lua")) P.mq_close(q)'
4	32	1	false
hi
~ nil\t.*timed out\t\d+
true
$ lua -e 'P = require("posix") print(P.mq_open("/lua", "r")) print(P.mq_open("bad", "rc"))'
~ nil\t/lua: No such file or directory\t\d+
~ nil\tbad: Invalid argument\t\d+
