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

$ ls /sys/tests | sort
acetest
count
crash
dltest
dltest.lua
fdtest
gfxdemo
gputest
hello
hello.txt
leak
luamod.so
luasec.lua
luasocket.lua
mqtest
pipetest
polltest
socktest
syscalls.lua
threadtest
tlstest
upper
wifitest
winsize
wmdemo
wmtest

$ ls /sys | grep -c .
~ [4-9][0-9]

$ ls /sys/init /sys/sh /sys/lua /sys/vi
/sys/init
/sys/lua
/sys/sh
/sys/vi

$ which ls sh lua vi
/sys/ls
/sys/sh
/sys/lua
/sys/vi

$ pwd
/sd/tmp/bt
