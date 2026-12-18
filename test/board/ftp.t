# ftp (task 17.2b) and the SDK FTP library on the board, against /sys/tests/ftpserv.lua on
# loopback: no Wi-Fi needed. Each case starts the server with -once (it ends when the
# client has gone) on its own port, logs the commands it sees in LOG, and gives it two
# seconds to come up. The root is the folder ftproot.
% timeout 60

$ mkdir ftproot ftproot/sub
$ lua -e 'for i = 1, 2200 do io.write(string.format("%031d\n", i)) end' > ftproot/big.bin
$ echo small > ftproot/sub/a.txt
$ ls -l ftproot/big.bin
~ .* 70400 .*

# --- get: byte-exact, and to stdout
$ lua /sys/tests/ftpserv.lua 5400 ftproot -once > LOG & sleep 2; ftp -q ftp://127.0.0.1:5400/big.bin GOT
~ \[\d+\]
$ sleep 1; cmp ftproot/big.bin GOT; grep -x '> TYPE I' LOG; grep -x '> EPSV' LOG; grep -x '> RETR /big.bin' LOG
> TYPE I
> EPSV
> RETR /big.bin
$ lua /sys/tests/ftpserv.lua 5401 ftproot -once > LOG & sleep 2; ftp ftp://127.0.0.1:5401/big.bin - | wc -c
~ \[\d+\]
~ \s*70400
$ lua /sys/tests/ftpserv.lua 5402 ftproot -once > LOG & sleep 2; ftp ftp://127.0.0.1:5402/sub/a.txt
~ \[\d+\]
$ sleep 1; cat a.txt; rm a.txt
small

# --- list: names, the long form, and the fallbacks
$ lua /sys/tests/ftpserv.lua 5403 ftproot -once > LOG & sleep 2; ftp ftp://127.0.0.1:5403/
~ \[\d+\]
big.bin
sub
$ sleep 1; grep -c '> MLSD' LOG
1
$ lua /sys/tests/ftpserv.lua 5404 ftproot -once > LOG & sleep 2; ftp -l ftp://127.0.0.1:5404/
~ \[\d+\]
~ -\s+70400  \d{4}-\d\d-\d\d \d\d:\d\d  big\.bin
~ d\s+\S+  \d{4}-\d\d-\d\d \d\d:\d\d  sub
$ lua /sys/tests/ftpserv.lua 5405 ftproot -once -nomlsd > LOG & sleep 2; ftp ftp://127.0.0.1:5405/
~ \[\d+\]
big.bin
sub
$ sleep 1; grep -c '> LIST' LOG
1
$ lua /sys/tests/ftpserv.lua 5406 ftproot -once -dos > LOG & sleep 2; ftp -l ftp://127.0.0.1:5406/
~ \[\d+\]
~ -\s+70400  .*  big\.bin
~ d\s+\S+  .*  sub
$ lua /sys/tests/ftpserv.lua 5407 ftproot -once -nomlsd -noepsv > LOG & sleep 2; ftp ftp://127.0.0.1:5407/
~ \[\d+\]
big.bin
sub
$ sleep 1; grep -c '> PASV' LOG
1
# a folder given without its slash is listed
$ lua /sys/tests/ftpserv.lua 5408 ftproot -once > LOG & sleep 2; ftp ftp://127.0.0.1:5408/sub
~ \[\d+\]
a.txt
$ test -f sub; echo $?
1

# --- upload: to a file URL, and to a folder URL
$ lua /sys/tests/ftpserv.lua 5409 ftproot -once > LOG & sleep 2; ftp -qu ftproot/big.bin ftp://127.0.0.1:5409/up.bin
~ \[\d+\]
$ sleep 1; cmp ftproot/up.bin ftproot/big.bin
$ lua /sys/tests/ftpserv.lua 5410 ftproot -once > LOG & sleep 2; ftp -qu ftproot/big.bin ftp://127.0.0.1:5410/sub/
~ \[\d+\]
$ sleep 1; cmp ftproot/sub/big.bin ftproot/big.bin; rm ftproot/up.bin ftproot/sub/big.bin

# --- errors
$ lua /sys/tests/ftpserv.lua 5411 ftproot -once > LOG & sleep 2; ftp ftp://127.0.0.1:5411/nosuch NOPE
~ \[\d+\]
~ ftp: /nosuch: 550 .*
? 1
$ test -f NOPE; echo $?
1
$ lua /sys/tests/ftpserv.lua 5412 ftproot -once > LOG & sleep 2; ftp ftp://bad:x@127.0.0.1:5412/x
~ \[\d+\]
~ ftp: 530 .*
? 1
$ ftp ftp://127.0.0.1:5499/x
~ ftp: 127\.0\.0\.1: .*
? 1
$ lua /sys/tests/ftpserv.lua 5413 ftproot -once -drop > LOG & sleep 2; ftp -q ftp://127.0.0.1:5413/big.bin DROPPED
~ \[\d+\]
~ ftp: /big\.bin: .*
? 1
$ test -f DROPPED; echo $?
1
$ ftp -u
~ usage: ftp .*
~  {7}ftp .*
~  {7}ftp .*
~  {7}ftp .*
? 2
$ ftp ftp://127.0.0.1:5413/x a b
~ usage: ftp .*
~  {7}ftp .*
~  {7}ftp .*
~  {7}ftp .*
? 2

# --- the prompt, scripted: open, cd, pwd, ls, mkdir, put, rename, size, get, rm, rmdir, close
$ printf 'open 127.0.0.1 5414\ncd sub\npwd\nls\nmkdir new\nlcd ftproot\n' > S
$ printf 'put big.bin\nrename big.bin moved.bin\nsize moved.bin\nget moved.bin\n' >> S
$ printf 'rm moved.bin\nrmdir new\nclose\nls\nquit\n' >> S
$ lua /sys/tests/ftpserv.lua 5414 ftproot -once > LOG & sleep 2; ftp -q < S
~ \[\d+\]
/sub
a.txt
70400
~ ftp: not connected
$ sleep 1; ls ftproot/sub; cmp ftproot/moved.bin ftproot/big.bin; grep -c '> STOR' LOG
a.txt
1
# a failing last command makes the status 1; an unknown one is reported
$ printf 'open 127.0.0.1 5415\nrm nosuch\n' > S
$ lua /sys/tests/ftpserv.lua 5415 ftproot -once > LOG & sleep 2; ftp < S
~ \[\d+\]
~ ftp: nosuch: 550 .*
? 1
$ printf 'frob\nsize x\nquit\n' | ftp
~ ftp: frob: unknown command .*
~ ftp: not connected
$ rm -r ftproot S LOG GOT
