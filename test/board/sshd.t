# sshd (task 14.12c), the start side: usage and the refusals to start. Logins and sessions
# are in test_sshd.py (they need Wi-Fi and the Pi's OpenSSH client).
% timeout 40

# --- usage
$ sshd -x
usage: sshd [-p PORT]
? 2
$ sshd -p 0
usage: sshd [-p PORT]
? 2
$ sshd -p 22 extra
usage: sshd [-p PORT]
? 2

# --- no password and no authorized_keys: nobody could log in
$ config unset remote.password
$ sh -c 'HOME=/tmp/nokeys; sshd -p 2224'
~ sshd: no way to log in: set a password \(config set remote\.password \.\.\.\) or list a key in /tmp/nokeys/\.ssh/authorized_keys
? 1

# --- a bad setting
$ config set remote.password pw
$ config set remote.allow x; sshd -p 2224; config unset remote.allow
sshd: remote.allow: 'x' is not lan or any
? 0

# --- the port is taken
$ nc -l -w 4 2225 &
~ \[\d+\]
# nc -l has no ready signal
$ sleep 1; sshd -p 2225
~ sshd: bind to port 2225 failed: .*
? 1
$ config unset remote.password
