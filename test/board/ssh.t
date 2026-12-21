# ssh (task 8.12c) without a real SSH server: usage, the user name, name
# lookup, a refused connection and a server that does not speak SSH, on
# loopback. The real OpenSSH tests are in test_ssh.py (they need Wi-Fi).
% timeout 40

# --- usage and the user name
$ ssh
usage: ssh [-p port] [-l user] [user@]host [command...]
? 255
$ ssh -p 0 u@127.0.0.1
ssh: bad port: 0
? 255
$ ssh 127.0.0.1
ssh: no user name: use user@host or config set ssh.user NAME
? 255

# --- ssh.user is used when the command line gives none
$ config set ssh.user nobody
$ ssh nosuch.invalid
~ ssh: cannot resolve nosuch\.invalid: .*
? 255
$ config unset ssh.user

# --- nothing listens
$ ssh -p 1 u@127.0.0.1
ssh: connect to 127.0.0.1 port 1: Connection refused
? 255

# --- a server that is not an SSH-2 server (plain junk lines before the version are
# allowed by the RFC, so a server that says SSH-1 is the test)
# nc -l has no ready signal
$ printf 'SSH-1.5-old\r\n' | nc -l 5200 > /dev/null & sleep 1; ssh -p 5200 u@127.0.0.1 true
~ \[\d+\]
ssh: not an SSH-2 server: SSH-1.5-old
? 255
