# RAM drive /tmp (14.25a): created by init at boot (1M), ramdisk create/delete, FAT behavior.

# --- the boot drive
$ ramdisk
~ /tmp: 1024 KB, [0-9]+ KB free
$ ls / | grep -c tmp
1
$ ramdisk create 1M; echo $?
ramdisk: create: File exists
1

# --- files, folders, mode bits
$ echo hi > /tmp/a; cat /tmp/a
hi
$ mkdir -p /tmp/x/y; mv /tmp/a /tmp/x/y/b; cat /tmp/x/y/b
hi
$ rm /tmp/x/y/b; rmdir /tmp/x/y /tmp/x; ls /tmp
$ cp /sys/tests/hello /tmp/h; chmod +x /tmp/h; /tmp/h
Hello, world!
argv[0] = "/tmp/h"
$ rm /tmp/h

# --- delete with a file open
$ /sys/tests/count 8 > /tmp/held &
~ \[[0-9]+\]
$ ramdisk delete; echo $?
ramdisk: files are open on /tmp; use -f
1
$ ramdisk delete -f; echo $?
0
$ ls /tmp
~ ls: .*/tmp.*: No such file or directory
? 1
$ ramdisk
no RAM drive
$ ramdisk delete; echo $?
0

# --- sizes
$ ramdisk create 32K; echo $?
ramdisk: create: Invalid argument
1
$ ramdisk create 5M; echo $?
ramdisk: create: Invalid argument
1
$ ramdisk create 1G; echo $?
ramdisk: bad size '1G'
~ usage: ramdisk .*
2
$ ramdisk create abc; echo $?
ramdisk: bad size 'abc'
~ usage: ramdisk .*
2
$ ramdisk frob; echo $?
~ usage: ramdisk .*
2
$ ramdisk create 256K; ramdisk; ls /tmp
~ /tmp: 256 KB, [0-9]+ KB free

# --- back to the boot state
$ ramdisk delete; ramdisk create; ramdisk
~ /tmp: 1024 KB, [0-9]+ KB free
