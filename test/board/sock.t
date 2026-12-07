# Sockets (task 8.8): socktest on loopback: TCP, UDP, IPv6, raw ICMP,
# non-blocking calls and timeouts, poll and select, kills while blocked in
# accept and recv (and the port free after), a socket as a child's stdio,
# the system's limit, the resolver and address text, bad uses,
# fcntl/dup/dup2. Ctrl-C while blocked is in test_terminal.py.
% timeout 60

$ /sys/tests/socktest
...
~ socktest: \d+ passed, 0 failed

# --- names: localhost and numbers need no network
$ /sys/tests/socktest resolve localhost
127.0.0.1
$ /sys/tests/socktest resolve ::1
::1
