# telnetd (task 8.6a), on loopback with our telnet client. The LAN filter
# can't be tried on loopback (host tests cover it). Raw mode, window resize
# and other clients: by hand (COVERAGE).
% timeout 40

# --- usage and setup errors
$ telnetd -x
usage: telnetd [-p PORT]
? 2
$ telnetd -p 0
usage: telnetd [-p PORT]
? 2
$ config unset telnetd.password; telnetd -p 2323
telnetd: no password set (config set telnetd.password ...)
? 1
$ config set telnetd.password pw
$ config set telnetd.allow x; telnetd -p 2323; config unset telnetd.allow
telnetd: telnetd.allow: 'x' is not lan or any
? 0

# --- start; a login with the right password
$ lua -e 'P=require("posix") f=P.open("LOG","w") pid=P.spawn({"/sys/sh/telnetd","-p","2323"},{stderr=f}) io.open("PID","w"):write(pid):close()'
$ sleep 1; cat LOG
telnetd: listening on port 2323
$ sh -c 'sleep 2; echo pw; sleep 1; echo "echo hi-\$TERM"; sleep 1; echo exit' | telnet 127.0.0.1 2323 > OUT; grep -c '^hi-xterm-16color' OUT
1
$ grep -c 'Ace of Clubs telnet' OUT
1
$ sleep 1; cat LOG
telnetd: listening on port 2323
~ telnetd: 127\.0\.0\.1: connected
~ telnetd: 127\.0\.0\.1: logged in
~ telnetd: 127\.0\.0\.1: shell ended
~ telnetd: 127\.0\.0\.1: closed

# --- 3 wrong passwords: the connection is closed
$ sh -c 'sleep 1; echo a; sleep 3; echo b; sleep 3; echo c; sleep 1' | telnet 127.0.0.1 2323 > OUT; grep -c 'Login incorrect' OUT
3
$ grep -c 'Connection closed' OUT
1

# --- a client that drops: the slot and the pty are freed
# (nc gives up after 2 s of silence and closes the socket with the shell still running)
$ sh -c 'sleep 1; echo pw; sleep 1' | nc -w 2 127.0.0.1 2323 > /dev/null; sleep 1; sh -c 'sleep 1; echo pw; sleep 1; echo exit' | telnet 127.0.0.1 2323 > OUT; grep -c 'Password' OUT
1

# --- 5 clients at once: the fifth is turned away (the first four wait at the password prompt)
$ sleep 6 | telnet 127.0.0.1 2323 > C1 &
~ \[\d+\]
$ sleep 6 | telnet 127.0.0.1 2323 > C2 &
~ \[\d+\]
$ sleep 6 | telnet 127.0.0.1 2323 > C3 &
~ \[\d+\]
$ sleep 6 | telnet 127.0.0.1 2323 > C4 &
~ \[\d+\]
$ sleep 1; telnet 127.0.0.1 2323 < /dev/null | grep -c 'too many sessions'
1
$ sleep 6

# --- killing telnetd ends its sessions and frees what they held
$ lua -e 'P=require("posix") P.kill(tonumber(io.open("PID"):read("a")),15) P.sleep(1)'
$ lua -e 'P=require("posix") f=P.open("LOG","w") pid=P.spawn({"/sys/sh/telnetd","-p","2323"},{stderr=f}) io.open("PID","w"):write(pid):close()'
$ sleep 1; sh -c 'sleep 1; echo pw; sleep 1; echo exit; sleep 1' | telnet 127.0.0.1 2323 | grep -c 'Password'
1
$ lua -e 'P=require("posix") P.kill(tonumber(io.open("PID"):read("a")),15) P.sleep(1)'
$ rm PID LOG OUT C1 C2 C3 C4
