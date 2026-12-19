# Boot state: init started sh with its environment; mounts; the ROM disk.

$ echo hello
hello

$ echo $PATH $HOME
/sys/sh:/sys/wm:/sd/bin /sd/home

$ /sys/tests/hello
Hello, world!
argv[0] = "/sys/tests/hello"

$ cat /sys/tests/hello.txt
Hello from the ROM disk!

$ ls / | sort
mq
sd
sys
tmp

$ ls /sys/tests | grep -c .
~ [1-9][0-9]

$ ls /sys/tests/hello /sys/tests/hello.txt
/sys/tests/hello
/sys/tests/hello.txt

$ ls /sys | grep -c .
10

$ ls /sys | grep -x -e README -e doc -e etc -e games -e init -e lualib -e sh -e tests -e wm | grep -c .
9

$ which wm
/sys/wm/wm

$ test -e /sys/ls; echo $?
1

$ ls /sys/init /sys/sh/sh /sys/sh/lua /sys/sh/vi
/sys/init
/sys/sh/lua
/sys/sh/sh
/sys/sh/vi

$ ls /sys/doc
README.md
credits.md
developer
game
internals
user

$ head -1 /sys/doc/README.md
~ ^# Ace of Clubs documentation$

$ ls /sys/doc/user/apps/gui | head -3
README.md
calc.md
files.md

# the documentation's pictures are in the ROM too (17.6d)
$ ls /sys/doc/developer/gui/img/ui-areas.png
/sys/doc/developer/gui/img/ui-areas.png

$ which ls sh lua vi
/sys/sh/ls
/sys/sh/sh
/sys/sh/lua
/sys/sh/vi

$ pwd
/sd/tmp/bt
