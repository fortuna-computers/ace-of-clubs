# Boot state: init started sh with its environment; mounts; the ROM disk.

$ echo hello
hello

$ echo $PATH $HOME
/rom /sd/home

$ /rom/tests/hello
Hello, world!
argv[0] = "/rom/tests/hello"

$ cat /rom/tests/hello.txt
Hello from the ROM disk!

$ ls / | sort
mq
rom
sd

$ ls /rom/tests | sort
acetest
count
crash
dltest
dltest.lua
fdtest
hello
hello.txt
leak
luamod.so
mqtest
pipetest
polltest
syscalls.lua
threadtest
upper
wifitest
winsize

$ ls /rom | grep -c .
~ [4-9][0-9]

$ ls /rom/init /rom/sh /rom/lua /rom/vi
/rom/init
/rom/lua
/rom/sh
/rom/vi

$ which ls sh lua vi
/rom/ls
/rom/sh
/rom/lua
/rom/vi

$ pwd
/sd/tmp/bt
