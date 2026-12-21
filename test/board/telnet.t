# telnet (task 8.9), on loopback with nc as the server: no Wi-Fi needed.
# Raw mode needs the real terminal: tried by hand. A listener is started in
# the background and given a second to come up (nc -l has no ready signal, and a probe
# connection would use up its only one).
% timeout 30

# --- a plain service
$ echo reply | nc -l 5100 & sleep 1; telnet 127.0.0.1 5100 < /dev/null
~ \[\d+\]
Trying 127.0.0.1...
Connected to 127.0.0.1.
Escape character is '^]'.
reply
Connection closed by foreign host.

# --- Enter goes as CR LF, and no Telnet bytes are sent unasked
$ sleep 3 | nc -l -w 2 5101 > F & sleep 1; echo hi | telnet 127.0.0.1 5101 > /dev/null
~ \[\d+\]

# nc -w 2 gives up after 2 s of silence: the wait is the timeout under test
$ sleep 3; od -An -tx1 F | tr -d '\n' | tr -s ' '
~ \s*68 69 0*d 0*a\s*

# --- negotiation: TTYPE, NAWS, SGA, an unknown option (REQ: IAC DO TTYPE,
# IAC SB TTYPE SEND IAC SE, IAC DO NAWS, IAC WILL SGA, IAC DO 0x27, x)
$ printf '\377\375\030\377\372\030\001\377\360\377\375\037\377\373\003\377\375\047x' > REQ
$ nc -l -w 2 5102 < REQ > ANS & sleep 1; telnet 127.0.0.1 5102 < /dev/null > OUT
~ \[\d+\]

# the same nc -w 2 timeout
$ sleep 2; od -An -v -tx1 ANS | tr -d '\n' | tr -s ' '
~ \s*ff fb 18 ff fa 18 0+ 58 54 45 52 4d 2d 31 36 43 4f 4c 4f 52 ff f0 ff fb 1f ff fa 1f 0+ 50 0+ 18 ff f0 ff fd 0*3 ff fc 27\s*

# --- usage and errors
$ telnet
usage: telnet host [port]
? 2
$ telnet 127.0.0.1 0
usage: telnet host [port]
? 2
$ telnet -x 127.0.0.1
usage: telnet host [port]
? 2
$ telnet 127.0.0.1 5999 < /dev/null
Trying 127.0.0.1...
telnet: connect to address 127.0.0.1: Connection refused
? 1
$ telnet no.such.host.invalid < /dev/null
~ telnet: no\.such\.host\.invalid: .*
? 1
