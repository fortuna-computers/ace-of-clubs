# gopher -p (task 8.10), on loopback with nc as the server: no Wi-Fi needed.
# The full-screen browser needs the real terminal and screen: tried by hand.
# Each case starts "nc -l PORT < FILE > REQ &" (REQ is the request as
# received) and gives it a second to come up.
% timeout 30

# --- a menu: labels, URLs, the dot line ends it
$ printf 'iWelcome\t\terror.host\t1\r\n' > MENU
$ printf '0About\t/a.txt\t127.0.0.1\t70\r\n' >> MENU
$ printf '1Dir\t/d\th.org\t7070\r\n.\r\n1Never\t/n\th\t70\r\n' >> MENU
$ nc -l 5200 < MENU > REQ & sleep 1; gopher -p gopher://127.0.0.1:5200/1/dir
~ \[\d+\]
~  {7}Welcome
~ \[TXT\] About\tgopher://127\.0\.0\.1/0/a\.txt
~ \[DIR\] Dir\tgopher://h\.org:7070/1/d

$ lua /sd/tests/bt.lua wait-file REQ dir; od -An -tx1 REQ | tr -d '\n' | tr -s ' '
~ \s*2f 64 69 72 0*d 0*a\s*

# --- text: dots unescaped, the dot line gone
$ printf 'one\r\n..dots\r\n.\r\nafter\r\n' > TXT
$ nc -l 5201 < TXT > REQ & sleep 1; gopher -p gopher://127.0.0.1:5201/0/t.txt
~ \[\d+\]
one
.dots

# --- search: selector TAB query
$ printf 'iResult\t\terror.host\t1\r\n.\r\n' > SRCH
$ nc -l 5202 < SRCH > REQ & sleep 1; gopher -p 'gopher://127.0.0.1:5202/7/s%09hello'
~ \[\d+\]
~  {7}Result

$ lua /sd/tests/bt.lua wait-file REQ hello; od -An -tx1 REQ | tr -d '\n' | tr -s ' '
~ \s*2f 73 0*9 68 65 6c 6c 6f 0*d 0*a\s*

# --- a binary comes out unchanged, whatever it holds
$ printf 'a\r\n.\r\n\000b\n' > BIN
$ nc -l 5203 < BIN > REQ & sleep 1; gopher -p gopher://127.0.0.1:5203/9/b.bin > OUT
~ \[\d+\]

$ lua /sd/tests/bt.lua wait-file OUT b; od -An -tx1 OUT | tr -d '\n' | tr -s ' '
~ \s*61 0*d 0*a 2e 0*d 0*a 0+ 62 0*a\s*

# --- usage and errors
$ gopher -p
usage: gopher [-p] [url]
? 2
$ gopher -x
usage: gopher [-p] [url]
? 2
$ gopher -p a b
usage: gopher [-p] [url]
? 2
$ gopher -p gopher://127.0.0.1:0/
gopher: gopher://127.0.0.1:0/: bad port
? 2
$ gopher -p http://example.org/
gopher: http://example.org/: not a gopher URL
? 2
$ gopher -p gopher://127.0.0.1/7/x
gopher: URL: search needs a query
? 1
$ gopher -p gopher://127.0.0.1:5999/
~ gopher: 127\.0\.0\.1: .*
? 1
$ gopher -p gopher://nosuchhost.invalid/
~ gopher: nosuchhost\.invalid: .*
? 1
