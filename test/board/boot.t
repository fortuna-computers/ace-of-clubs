# Boot state: init started sh with its environment; mounts; the ROM disk.

$ echo hello
hello

$ echo $PATH $HOME
/bin /sd/home

$ /bin/tests/hello
Hello, world!
argv[0] = "/bin/tests/hello"

$ cat /bin/tests/hello.txt
Hello from the ROM disk!

$ ls / | sort
bin
mq
sd

$ ls /bin/tests | sort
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

$ ls /bin | grep -c .
~ [4-9][0-9]

$ ls /bin/init /bin/sh /bin/lua /bin/vi
/bin/init
/bin/lua
/bin/sh
/bin/vi

$ which ls sh lua vi
/bin/ls
/bin/sh
/bin/lua
/bin/vi

$ pwd
/sd/tmp/bt
