# Boot state: init started sh with its environment; mounts; the ROM disk.
# Checks the state of a fresh boot.
% reboot

$ echo hello
hello

$ echo $PATH $HOME
/sys/sh:/sys/wm:/sd/bin /sd/home

$ /sd/tests/hello
Hello, world!
argv[0] = "/sd/tests/hello"

$ cat /sd/tests/hello.txt
Hello from the ROM disk!

$ ls / | sort
mq
sd
sys
tmp

# The test programs are the archive /sys/tests.tgz, unpacked to /sd/tests by the
# runner (16.59); the samples users run are in /sys/demos.
$ ls /sd/tests | grep -c .
~ [1-9][0-9]

$ ls /sd/tests/hello /sd/tests/hello.txt
/sd/tests/hello
/sd/tests/hello.txt

% timeout 30
$ cmp /sys/tests.tgz /sd/tests.tgz; echo $?
0
% timeout 10

$ tar -tzf /sys/tests.tgz | grep -x tests/hello
tests/hello

$ ls /sys/demos/uidemo /sys/demos/catch/main.lua
/sys/demos/catch/main.lua
/sys/demos/uidemo

$ ls /sys | grep -c .
17

$ ls /sys | grep -x -e README -e demos -e doc -e etc -e games -e init -e lualib -e sh -e tests -e tests.tgz -e wm | grep -c .
11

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
chip8.md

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
