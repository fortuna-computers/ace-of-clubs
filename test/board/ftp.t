# ftp (task 17.2b) and the SDK FTP library on the board, against /sd/tests/ftpserv.lua on
# loopback: no Wi-Fi needed. Each case starts the server with -once (it ends when the
# client has gone) on its own port, logs the commands it sees in srv.out, and
# the test waits for its "# listening" line (-ready), then for it to end (bt.lua). The root is the folder ftproot.
% timeout 60

$ mkdir ftproot ftproot/sub
$ lua -e 'for i = 1, 2200 do io.write(string.format("%031d\n", i)) end' > ftproot/big.bin
$ echo small > ftproot/sub/a.txt
$ ls -l ftproot/big.bin
~ .* 70400 .*

# --- get: byte-exact, and to stdout
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5400 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp -q ftp://127.0.0.1:5400/big.bin GOT
$ lua /sd/tests/bt.lua wait-exit srv
$ cmp ftproot/big.bin GOT; grep -x '> TYPE I' srv.out; grep -x '> EPSV' srv.out; grep -x '> RETR /big.bin' srv.out
> TYPE I
> EPSV
> RETR /big.bin
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5401 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://127.0.0.1:5401/big.bin - | wc -c
~ \s*70400
$ lua /sd/tests/bt.lua wait-exit srv
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5402 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://127.0.0.1:5402/sub/a.txt
$ lua /sd/tests/bt.lua wait-exit srv
$ cat a.txt; rm a.txt
small

# --- list: names, the long form, and the fallbacks
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5403 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://127.0.0.1:5403/
big.bin
sub
$ lua /sd/tests/bt.lua wait-exit srv
$ grep -c '> MLSD' srv.out
1
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5404 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp -l ftp://127.0.0.1:5404/
~ -\s+70400  \d{4}-\d\d-\d\d \d\d:\d\d  big\.bin
~ d\s+\S+  \d{4}-\d\d-\d\d \d\d:\d\d  sub
$ lua /sd/tests/bt.lua wait-exit srv
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5405 ftproot -once -nomlsd -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://127.0.0.1:5405/
big.bin
sub
$ lua /sd/tests/bt.lua wait-exit srv
$ grep -c '> LIST' srv.out
1
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5406 ftproot -once -dos -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp -l ftp://127.0.0.1:5406/
~ -\s+70400  .*  big\.bin
~ d\s+\S+  .*  sub
$ lua /sd/tests/bt.lua wait-exit srv
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5407 ftproot -once -nomlsd -noepsv -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://127.0.0.1:5407/
big.bin
sub
$ lua /sd/tests/bt.lua wait-exit srv
$ grep -c '> PASV' srv.out
1
# a folder given without its slash is listed
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5408 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://127.0.0.1:5408/sub
a.txt
$ test -f sub; echo $?
1

# --- upload: to a file URL, and to a folder URL
$ lua /sd/tests/bt.lua wait-exit srv
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5409 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp -qu ftproot/big.bin ftp://127.0.0.1:5409/up.bin
$ lua /sd/tests/bt.lua wait-exit srv
$ cmp ftproot/up.bin ftproot/big.bin
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5410 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp -qu ftproot/big.bin ftp://127.0.0.1:5410/sub/
$ lua /sd/tests/bt.lua wait-exit srv
$ cmp ftproot/sub/big.bin ftproot/big.bin; rm ftproot/up.bin ftproot/sub/big.bin

# --- errors
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5411 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://127.0.0.1:5411/nosuch NOPE
~ ftp: /nosuch: 550 .*
? 1
$ test -f NOPE; echo $?
1
$ lua /sd/tests/bt.lua wait-exit srv
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5412 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp ftp://bad:x@127.0.0.1:5412/x
~ ftp: 530 .*
? 1
$ ftp ftp://127.0.0.1:5499/x
~ ftp: 127\.0\.0\.1: .*
? 1
$ lua /sd/tests/bt.lua wait-exit srv
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5413 ftproot -once -drop -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp -q ftp://127.0.0.1:5413/big.bin DROPPED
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
$ lua /sd/tests/bt.lua wait-exit srv
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5414 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp -q < S
/sub
a.txt
70400
~ ftp: not connected
$ lua /sd/tests/bt.lua wait-exit srv
$ ls ftproot/sub; cmp ftproot/moved.bin ftproot/big.bin; grep -c '> STOR' srv.out
a.txt
1
# a failing last command makes the status 1; an unknown one is reported
$ printf 'open 127.0.0.1 5415\nrm nosuch\n' > S
$ lua /sd/tests/bt.lua spawn srv /sys/sh/lua /sd/tests/ftpserv.lua 5415 ftproot -once -ready
$ lua /sd/tests/bt.lua wait-file srv.out listening
$ ftp < S
~ ftp: nosuch: 550 .*
? 1
$ printf 'frob\nsize x\nquit\n' | ftp
~ ftp: frob: unknown command .*
~ ftp: not connected
$ lua /sd/tests/bt.lua wait-exit srv
$ rm -r ftproot S srv.out srv.err srv.pid GOT
