# bt.lua (task 16.65d), the helper the other files use to wait for a condition:
# usage errors (exit 2), a timeout that names what it waited for (exit 1),
# wait-file (also with text) on a file a background line makes, spawn / wait-exit /
# stop on a sleeping process, and wait-port against ftpserv.lua. The window and WM
# commands are checked by wm.t and notepad.t (they need the card).
% timeout 60

$ lua /sd/tests/bt.lua; echo $?
...
2
$ lua /sd/tests/bt.lua nosuch; echo $?
...
2
$ lua /sd/tests/bt.lua -t 0 wait-file x; echo $?
...
2
$ lua /sd/tests/bt.lua wait-file; echo $?
...
2

# --- a timeout names what it waited for
$ lua /sd/tests/bt.lua -t 1 wait-file nosuch
bt: timed out after 1 s waiting for file nosuch
? 1
$ lua /sd/tests/bt.lua -t 1 wait-file nosuch hello
bt: timed out after 1 s waiting for text 'hello' in nosuch
? 1
$ lua /sd/tests/bt.lua -t 1 wait-port 2999
bt: timed out after 1 s waiting for TCP port 2999
? 1
$ lua /sd/tests/bt.lua wait-exit nosuch
bt: no nosuch.pid (was nosuch started?)
? 1

# --- wait-file: the file appears (and then its text) one second later
$ rm -f f1 f2
$ sh -c 'sleep 1; echo x > f1' &
~ \[\d+\]
$ lua /sd/tests/bt.lua wait-file f1; echo $?
0
$ sh -c 'sleep 1; echo hello > f2' &
~ \[\d+\]
$ lua /sd/tests/bt.lua wait-file f2 hello; echo $?
0

# --- spawn, wait-exit, stop
$ lua /sd/tests/bt.lua spawn sl /sys/sh/sleep 30
$ test -s sl.pid; echo $?
0
$ lua /sd/tests/bt.lua -t 1 wait-exit sl
~ bt: timed out after 1 s waiting for process sl \(pid \d+\) to end
? 1
$ lua /sd/tests/bt.lua stop sl; echo $?
0
$ lua /sd/tests/bt.lua wait-exit sl; echo $?
0
$ lua /sd/tests/bt.lua spawn sh2 /sys/sh/echo hi
$ lua /sd/tests/bt.lua wait-exit sh2
$ cat sh2.out
hi
$ lua /sd/tests/bt.lua spawn bad /nosuch/prog
~ bt: can't start /nosuch/prog: .*
? 1

# --- wait-port: the server is listening when it returns
$ lua /sd/tests/bt.lua spawn ftp /sys/sh/lua /sd/tests/ftpserv.lua 2121 /sd/tmp/bt
$ lua /sd/tests/bt.lua wait-port 2121; echo $?
0
$ lua /sd/tests/bt.lua stop ftp
$ lua /sd/tests/bt.lua -t 1 wait-port 2121
bt: timed out after 1 s waiting for TCP port 2121
? 1
