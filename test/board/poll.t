# poll() and select() (task 6.4): polltest, a poll woken by a queue, mq recv
# on several queues, and Lua's posix.poll. Typed input and Ctrl-C while in
# poll are in test_terminal.py.
% timeout 30

$ /sd/tests/polltest
...
~ polltest: \d+ passed, 0 failed

# The sleep 1 below is the delay the poll must wait through.
# --- a poll on stdin and a queue ends when the queue gets a message
$ sh -c 'sleep 1; mq send /polltest via queue' & /sd/tests/polltest wait
~ \[\d+\]
waiting
queue: via queue

# --- mq recv on several queues: each message after its queue's name
$ mq recv -c 2 /a /b > got & lua /sd/tests/bt.lua wait-file /mq/b
~ \[\d+\]
$ mq send /b to b; mq send /a to a; lua /sd/tests/bt.lua wait-file got '/a: to a'; cat got
/b: to b
/a: to a
$ mq recv -t 1 /x /y
mq: timed out
? 1
$ mq recv -t 1 /x
mq: /x: timed out
? 1

# --- Lua: nothing, then data, then the writer gone
$ lua -e 'P = require("posix") r, w = P.pipe() t = {[r] = {events = {IN = true}}} print(P.poll(t, 0.1)) P.write(w, "x") print(P.poll(t), t[r].revents.IN) w:close() print(P.poll(t, 0), t[r].revents.HUP)'
0
1	true
1	true
