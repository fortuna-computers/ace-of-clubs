# sbase tools: each tool once or twice, on files in the scratch directory.

$ printf 'banana\napple\ncherry\napple\n' > fruit; cat fruit
banana
apple
cherry
apple

# --- echo, printf, true, false
$ echo -n abc; echo
abc
$ printf '%s-%d-%x|%5s|%-3s|\n' a 42 255 r l
a-42-ff|    r|l  |
$ printf '%03d %.2f %c\n' 7 3.14159 xyz
007 3.14 x
$ true; echo $?; false; echo $?
0
1

# --- cat, head, tail, wc
$ cat fruit fruit | wc -l
~ \s*8
$ cat -u fruit | head -n 1
banana
$ head -n 2 fruit
banana
apple
$ tail -n 2 fruit
cherry
apple
$ tail -n +3 fruit
cherry
apple
$ seq 100 | head
1
2
3
4
5
6
7
8
9
10
$ wc fruit
~ \s*4\s+4\s+26 fruit
$ wc -c fruit; wc -w < fruit
~ \s*26 fruit
~ \s*4

# --- sort, uniq, cut, tr
$ sort fruit
apple
apple
banana
cherry
$ sort -r fruit | head -n 1
cherry
$ sort -u fruit
apple
banana
cherry
$ printf '10\n9\n100\n' | sort -n
9
10
100
$ sort fruit | uniq -c
~ \s*2 apple
~ \s*1 banana
~ \s*1 cherry
$ sort fruit | uniq -d
apple
$ echo a:b:c:d | cut -d : -f 2,4
b:d
$ echo abcdef | cut -c 2-4
bcd
$ echo hello | tr a-z A-Z
HELLO
$ echo hello | tr -d l
heo
$ echo aaabbb | tr -s ab
ab

# --- grep (musl regex)
$ grep an fruit
banana
$ grep -c apple fruit
2
$ grep -v a fruit
cherry
$ grep -n cherry fruit
3:cherry
$ grep -E '^(ap|ch)' fruit
apple
cherry
apple
$ grep -i BANANA fruit
banana
$ grep 'p\{2\}' fruit
apple
apple
$ grep -l apple fruit /sd/tests/hello.txt
fruit
$ grep nomatch fruit; echo $?
1
$ grep x nosuchfile; echo $?
grep: fopen nosuchfile: No such file or directory
2
$ grep -q apple fruit; echo $?
0
$ grep -e '[[:digit:]]' -e an fruit
banana

# --- sed
$ sed 's/an/AN/g' fruit | head -n 1
bANANa
$ sed -n '2p' fruit
apple
$ sed '1d;3d' fruit
apple
apple
$ sed -E 's/(a)(p+)/\2\1/' fruit | sed -n 2p
ppale
$ echo hello world | sed 's/o/0/2'
hello w0rld
$ printf 'a\nb\nc\n' | sed -n '$p'
c
$ sed '/cherry/q' fruit
banana
apple
cherry

# --- seq, basename, dirname
$ seq 3
1
2
3
$ seq 2 2 8
2
4
6
8
$ seq -s , 5
1,2,3,4,5
$ basename /a/b/c.txt; basename /a/b/c.txt .txt; dirname /a/b/c.txt; dirname c
c.txt
c
/a/b
.

# --- tee, od, cmp, strings
$ echo tee-test | tee t1 t2 > t3; cat t1 t2 t3
tee-test
tee-test
tee-test
$ echo -n AB | od -A x -t x1 -t c
~ 0+\s+41\s+42
~ \s+A\s+B
~ 0+2
$ printf 'abc' | od -t x1
~ 0+\s+61\s+62\s+63
~ 0+3
$ cmp t1 t2; echo $?
0
$ echo other > t4; cmp t1 t4; echo $?
~ t1 t4 differ: .*
1
$ strings /sd/tests/hello | grep -c 'Hello, world'
1

# --- test and [
$ test -f fruit; echo $?; test -d fruit; echo $?; test -d /sys; echo $?
0
1
0
$ [ abc = abc ]; echo $?; [ 3 -lt 2 ]; echo $?
0
1
$ [ -n "" ]; echo $?; [ -z "" ]; echo $?
1
0
$ test -e nosuchfile; echo $?; test ! -e nosuchfile; echo $?
1
0
$ test -s fruit; echo $?; touch empty; test -s empty; echo $?
0
1

# --- env, printenv, which
$ printenv HOME
/sd/home
$ env | grep '^PATH='
PATH=/sys/sh:/sys/wm:/sd/bin
$ env FOO=bar printenv FOO
bar
# Crashed the chip on 2026-12-06: printenv got environ == NULL.
$ env -i printenv | wc -l
~ \s*0
$ env false; echo $?
1
$ which cat; which nosuch; echo $?
/sys/sh/cat
which: nosuch: not an external command
2

# --- date, sleep
$ date +%Y
~ 20[2-9][0-9]
$ date
~ [A-Z][a-z]{2} [A-Z][a-z]{2} [ 0-9]\d \d\d:\d\d:\d\d \w+ 20\d\d
# the sleep is the thing under test
$ sleep 1; echo slept
slept

# --- files: touch, cp, mv, rm, mkdir, rmdir, ls
$ touch a; ls a; touch -t 202001021530 a; ls -l a
a
~ -rw-r--r-- .* Jan 02  2020 a
$ mkdir dir; cp fruit dir/; ls dir; cmp fruit dir/fruit; echo $?
fruit
0
$ cp -r dir dir2; ls dir2
fruit
$ mv dir2/fruit dir2/moved; ls dir2
moved
$ mv dir2 dir3; ls -d dir3; ls -d dir2
dir3
ls: lstat dir2: No such file or directory
? 1
$ rm dir3/moved; rmdir dir3; ls dir3; echo $?
ls: lstat dir3: No such file or directory
1
$ rmdir dir
rmdir: rmdir dir: Directory not empty
? 1
$ rm -r dir; ls
a
empty
fruit
t1
t2
t3
t4
$ mkdir -p p/q/r; ls -R p
q

p/q:
r

p/q/r:
$ rm nosuch; echo $?
rm: stat nosuch: No such file or directory
1
$ rm -f nosuch; echo $?
0
$ ls -l fruit
~ -rw-r--r-- +0 0 +0 +26 \w{3} [ \d]\d [ \d][\d:]{4} fruit
$ ls -a | head -n 3
a
empty
fruit
$ env NO_COLOR=1 ls /sd/tests | head -n 1
acetest

# --- find, xargs, du
$ mkdir -p f1/f2; touch f1/x.c f1/f2/y.c f1/z.h; find f1 -name '*.c' | sort
f1/f2/y.c
f1/x.c
$ find f1 -type d | sort
f1
f1/f2
$ find f1 -name '*.h' -exec echo found {} ';'
found f1/z.h
$ find f1 -name '*.c' -exec echo {} + | wc -w
~ \s*2
$ printf 'one\ntwo\nthree\n' | xargs echo
one two three
$ printf 'a\nb\nc\n' | xargs -n 1 echo x
x a
x b
x c
$ find f1 -name '*.c' | xargs rm; find f1 -type f
f1/z.h
$ du -s /sd/tests | cut -f 2
/sd/tests
$ du -k fruit
~ \d+\s+fruit

# --- tail -f stops with Ctrl-C (sent by the timeout): see test_terminal.py

# --- ps and kill (18.6.1)
$ ps | head -n 1
  PID  PPID STATE     THR     MEM NAME
$ ps | grep -c ' ps$'
1
$ ps -x; echo $?
usage: ps
1
$ sleep 30 & echo started
~ \[\d+\]
started
$ ps | grep -c ' sleep$'
1
# the sleep gives the killed process time to leave
$ ps | grep ' sleep$' | cut -c1-5 | xargs kill; sleep 1; ps | grep ' run .* sleep$' | wc -l
~ \s*0
$ kill -l | grep -c -x -e TERM -e KILL
2
$ kill 9999; echo $?
kill: kill 9999: No such process
1
$ kill -s BOGUS 1; echo $?
~ .*bad signal name
1
$ uname -s; uname -m
Ace of Clubs
esp32s3
$ uname -r | grep -c -E '^[0-9]'
1
$ uname -a | grep -c -E '^Ace of Clubs .* esp32s3$'
1
$ uname -x; echo $?
usage: uname [-amnrsv]
1
