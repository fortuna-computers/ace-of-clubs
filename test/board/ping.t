# ping (task 8.14), on loopback: no Wi-Fi needed. The Ctrl-C stop is
# interactive: test_terminal.py.
% timeout 30

$ ping -c 3 127.0.0.1
PING 127.0.0.1 (127.0.0.1): 56 data bytes
~ 64 bytes from 127\.0\.0\.1: icmp_seq=1 ttl=\d+ time=\d+\.\d{3} ms
~ 64 bytes from 127\.0\.0\.1: icmp_seq=2 ttl=\d+ time=\d+\.\d{3} ms
~ 64 bytes from 127\.0\.0\.1: icmp_seq=3 ttl=\d+ time=\d+\.\d{3} ms
--- 127.0.0.1 ping statistics ---
3 packets transmitted, 3 received, 0% packet loss
~ round-trip min/avg/max = \d+\.\d{3}/\d+\.\d{3}/\d+\.\d{3} ms

$ ping -c 2 ::1
PING ::1 (::1): 56 data bytes
~ 64 bytes from ::1: icmp_seq=1( ttl=\d+)? time=\d+\.\d{3} ms
~ 64 bytes from ::1: icmp_seq=2( ttl=\d+)? time=\d+\.\d{3} ms
--- ::1 ping statistics ---
2 packets transmitted, 2 received, 0% packet loss
~ round-trip min/avg/max = .*

$ ping -c 1 -s 0 127.0.0.1 | grep -c '^8 bytes from'
1
$ ping -c 1 -s 1472 127.0.0.1 | grep -c '^1480 bytes from'
1

# stdin not a terminal: Ctrl-C handling is left alone
$ echo | ping -c 1 127.0.0.1 | tail -n 2
1 packets transmitted, 1 received, 0% packet loss
~ round-trip min/avg/max = .*

$ ping
usage: ping [-c count] [-s size] host
? 2
$ ping -c 0 x
usage: ping [-c count] [-s size] host
? 2
$ ping -s 1473 x
usage: ping [-c count] [-s size] host
? 2
$ ping -z x
usage: ping [-c count] [-s size] host
? 2
$ ping -c 1 nosuchhost.invalid
~ ping: nosuchhost\.invalid: .*
? 2
