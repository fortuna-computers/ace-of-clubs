# File system: /sd read-write (FAT), /sys read-only, mount points, names, limits.

# (sh has no globbing: * is a plain character)

# --- mkdir -p through a mount point (found 2026-12-06: mkdir("/sd") gives EINVAL, not EEXIST)
$ mkdir -p /sd/tmp/bt/deep/er; ls /sd/tmp/bt
deep
$ mkdir /sd; echo $?
mkdir: mkdir /sd: File exists
1
$ mkdir /sys/x; echo $?
~ mkdir: mkdir /sys/x: .*
1

# --- /sys is read-only
$ echo x > /sys/new
~ sh: /sys/new: .*
? *
# rm asks before removing a file it may not write (access W_OK fails) when
# stdin is a terminal, so it reads from /dev/null here.
$ rm /sys/README < /dev/null; echo $?
rm: cannot remove '/sys/README': Read-only file system
1
$ touch /sys/tests/zipped.txt; echo $?
~ touch: .*
1
$ cp /sys/README .; cmp /sys/README README; echo $?
0
$ ls /sys/tests/nothing; echo $?
ls: lstat /sys/tests/nothing: No such file or directory
1
$ cd /sys/tests; pwd; ls zipped.txt; cd /sd/tmp/bt
/sys/tests
zipped.txt
$ cat /sys/tests
~ cat: .*
? 1

# --- compressed files on /sys (16.61): inflated at open, read as plain files
$ wc -c /sys/tests/zipped.txt
36000 /sys/tests/zipped.txt
$ ls -l /sys/tests/zipped.txt | grep -c 36000
1
$ sed -n 500p /sys/tests/zipped.txt; tail -n 1 /sys/tests/zipped.txt; head -n 1 /sys/tests/zipped.txt
line 0500 of the compressed fixture
line 1000 of the compressed fixture
line 0001 of the compressed fixture
$ cat /sys/tests/zipped.txt /sys/tests/zipped.txt | wc -l
2000
$ grep -c "Ace of Clubs documentation" /sys/doc/README.md
1
$ cp /sys/tests/zipped.txt .; cmp /sys/tests/zipped.txt zipped.txt; echo $?
0
$ rm zipped.txt

# --- paths
$ mkdir sub; cd sub; pwd; cd ../sub/./..; pwd
/sd/tmp/bt/sub
/sd/tmp/bt
$ cd ////sd//tmp/; pwd; cd /sd/tmp/bt
/sd/tmp
$ cd /; ls sd/tmp/bt | grep sub; cd /sd/tmp/bt
sub
$ cd ..; cd ..; cd ..; cd ..; pwd; cd /sd/tmp/bt
/

# --- writing, appending, overwriting, sizes
$ seq 1 20000 > big; wc -c big; tail -n 1 big
~ \s*108894 big
20000
$ cp big big2; cmp big big2; echo $?; rm big2
0
$ seq 1 5 > s; seq 6 7 >> s; wc -l < s; echo x > s; cat s
~ \s*7
x
$ printf '' > zero; wc -c zero
~ \s*0 zero
$ cat /sys/sh/lua > bin; cmp /sys/sh/lua bin; echo $?
0

# --- rename and remove rules
$ echo a > r1; echo b > r2; mv r1 r2; cat r2; ls r1
a
ls: lstat r1: No such file or directory
? 1
$ mkdir rd; mv r2 rd; ls rd
r2
$ rm rd; echo $?
~ rm: .*rd.*
1
$ rmdir r2nope; echo $?
~ rmdir: .*
1
$ mkdir Md; mv Md md/x; echo $?; ls -d Md
~ mv: .*
1
Md
$ rmdir Md
$ rm -r rd; ls rd
ls: lstat rd: No such file or directory
? 1

# --- names: spaces, UTF-8, long, case
$ echo sp > 'with space'; cat 'with space'; ls 'with space'
sp
with space
$ echo u > ação.txt; ls ação.txt; cat ação.txt
ação.txt
u
$ echo z > 日本; ls 日本
日本
$ echo L > aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa; cat aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
L
$ echo C > Case.txt; cat case.txt
C

# --- deep trees (rm -r and du stop at about 29 levels: one fd per level)
$ mkdir -p t/1/2/3/4/5/6/7/8/9/10/11; touch t/1/2/3/4/5/6/7/8/9/10/11/leaf; find t -name leaf
t/1/2/3/4/5/6/7/8/9/10/11/leaf
$ du t | tail -n 1 | cut -f 2
t
$ rm -r t; ls t
ls: lstat t: No such file or directory
? 1

# --- many files in one directory
$ mkdir many; cd many; seq 1 150 | xargs touch; ls | wc -l; cd ..
~ \s*150
$ ls many | sort -n | tail -n 1
150
$ rm -r many; ls many; echo $?
ls: lstat many: No such file or directory
1

# --- disk space, mounts (from the kernel calls)
$ du -s . | cut -f 2
.
$ ls /sd | grep -c tmp
1
