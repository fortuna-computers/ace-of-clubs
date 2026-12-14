# Boot state: init started sh with its environment; mounts; the ROM disk.

$ echo hello
hello

$ echo $PATH $HOME
/sys /sd/home

$ /sys/tests/hello
Hello, world!
argv[0] = "/sys/tests/hello"

$ cat /sys/tests/hello.txt
Hello from the ROM disk!

$ ls / | sort
mq
sd
sys

$ ls /sys/tests | grep -c .
~ [1-9][0-9]

$ ls /sys/tests/hello /sys/tests/hello.txt
/sys/tests/hello
/sys/tests/hello.txt

$ ls /sys | grep -c .
~ [4-9][0-9]

$ ls /sys/init /sys/sh /sys/lua /sys/vi
/sys/init
/sys/lua
/sys/sh
/sys/vi

$ ls /sys/doc
README.md
developer
internals
user

$ head -1 /sys/doc/README.md
~ ^# Ace of Clubs documentation$

$ ls /sys/doc/user/apps/gui | head -3
README.md
calc.md
files.md

$ which ls sh lua vi
/sys/ls
/sys/sh
/sys/lua
/sys/vi

$ pwd
/sd/tmp/bt
