# sh: syntax, variables, redirections, pipes, built-ins, aliases, sh -c.
# (sh has no &&, ||, if, for or functions yet.)

# --- quoting and words
$ echo a   b    c
a b c
$ echo 'a   b'  "c   d"
a   b c   d
$ echo 'single $HOME'  "double $HOME"
single $HOME double /sd/home
$ echo a\ b \$HOME
a b $HOME
$ echo "it's" 'say "hi"'
it's say "hi"
$ echo ab""cd''ef
abcdef
$ echo ''
\
$! echo "unclosed
~ sh: .*
? *

# --- variables
$ X=hello; echo $X ${X}world "$X"
hello helloworld hello
$ X=1; unset X; echo [$X]
[]
$ echo [$NOPE_NOT_SET]
[]
$ Y='a b'; echo $Y
a b
$ unset A=B
unset: A=B: not a variable name
? 1
$ X=5; set
...
PATH=/sys/sh:/sys/wm:/sd/bin
...
X=5
...
$ set | grep x
~ sh: built-ins .*
? *

# --- exit status
$ false; echo $?
1
$ true; echo $?
0
$ nosuchprogram; echo $?
sh: nosuchprogram: command not found
127
$ /sd/tests/hello.txt; echo $?
sh: /sd/tests/hello.txt: permission denied (chmod +x /sd/tests/hello.txt?)
126
$ /sys/nothing; echo $?
sh: /sys/nothing: no such file
~ 12[0-9]
$ sh -c 'exit 7'; echo $?
7

# --- ; and pipes
$ echo one; echo two
one
two
$ echo hello | cat | cat | tr a-z A-Z
HELLO
$ seq 1 1000 | tail -n 1
1000
$ seq 1 200 | grep 7 | wc -l
~ \s*38
$ false | true; echo $?
0
$ true | false; echo $?
1
$! echo a | ; echo b
~ sh: .*
? *

# --- redirections
$ echo first > f.txt; echo second >> f.txt; cat f.txt
first
second
$ echo over > f.txt; cat < f.txt
over
$ wc -l < f.txt
1
$! echo x > ; echo b
~ sh: .*
? *
$! echo x > a b
...
? *
$ < f.txt cat
over
$ cat < nosuchfile
sh: nosuchfile: No such file or directory
? *
$ echo to-rom > /sys/x
~ sh: /sys/x: .*
? *

# --- fd redirections (18.6.2)
$ ls /nosuch 2> e.txt; grep -c nosuch e.txt
1
$ ls /nosuch 2>> e.txt; wc -l < e.txt
2
$ rm e.txt; ls /nosuch 2>&1 | wc -l
1
$ sh -c 'echo out; echo err >&2' > o.txt 2>&1; wc -l < o.txt
2
$ rm o.txt; sh -c 'echo out; echo err >&2' 2>&1 > o.txt | wc -l
1
$ cat o.txt
out
$ sh -c 'echo oops >&2' 2> e.txt; cat e.txt
oops
$ echo 2 > d.txt; cat d.txt
2
$! echo x 3> f
~ sh: 3>: .*
? *
$! echo x >&-
~ sh: .*
? *
$ cd / 2> e.txt
~ sh: built-ins .*
? *

# --- positional parameters (sh -c)
$ sh -c 'echo $0 $1 $2 $#' name a b
name a b 2
$ sh -c 'echo $@; echo $*' n 1 2 3
1 2 3
1 2 3
$ sh -c 'shift; echo $1 $#' n a b c
b 2
$ sh -c 'shift 2; echo $1 $#' n a b c
c 1
$ sh -c 'shift 5' n a
shift: 5: more than the 1 parameters
? *
$ sh -c 'echo ${10}' n 1 2 3 4 5 6 7 8 9 ten
ten
$ sh -c
sh: -c: a command is needed
? *
$ sh -c 'echo $?; false; echo $?'
0
1

# --- built-ins
$ cd /sys; pwd; cd /sd/tmp/bt; pwd
/sys
/sd/tmp/bt
$ cd /nonexistent; echo $?
cd: /nonexistent: No such file or directory
1
$ mkdir d1; cd d1; pwd; cd ..; pwd
/sd/tmp/bt/d1
/sd/tmp/bt
$ cd; pwd; cd /sd/tmp/bt
/sd/home
$ exit nope
exit: nope: not a number
? *
$ jobs
$ cd /sd/tests; hello | head -n 1; cd /sd/tmp/bt
Hello, world!
$ pwd | cat
~ sh: built-ins .*
? 2
$ cd /sys | cat
~ sh: built-ins .*
? *

# --- current directory is searched first, then PATH
$ cp /sd/tests/hello myprog; myprog | head -n 1
Hello, world!
$ ./myprog | head -n 1
Hello, world!
$ PATH=/nowhere; ls; /sys/sh/echo $?; PATH=/sys/sh:/sys/wm
sh: ls: command not found
127

# --- aliases (a line is expanded before it runs: define on one line, use on the next)
$ alias hi='echo hi there'
$ hi
hi there
$ alias ll='ls -l'
$ alias ll
alias ll='ls -l'
$ alias up='tr a-z A-Z'
$ echo abc | up
ABC
$ alias two='echo one; echo two'
$ two
one
two
$ alias e1=e2; alias e2='echo end'
$ e1
end
$ alias loop='loop x'
$ loop; echo $?
sh: loop: command not found
127
$ alias q='echo Q'
$ 'q'; echo $?
sh: q: command not found
127
$ alias gone='echo x'; unalias gone
$ gone
sh: gone: command not found
? 127
$ unalias nosuch
unalias: nosuch: not found
? 1
$ alias nosuchalias
alias: nosuchalias: not found
? 1
$ unalias -a; alias
$ alias 'bad name=x'
~ alias: .*
? 1

# --- background jobs
$ /sd/tests/count 1 > bg.out &
~ \[[0-9]+\]
$ lua /sd/tests/bt.lua wait-file bg.out 1; cat bg.out
1

# timing under test: the job must outlive the prompt
$ sh -c 'sleep 1 | nosuchprog & sleep 2'
...
~ \[[0-9]+\] exit 127  sleep 1 \| nosuchprog
$ echo keep > keep.out; $NOSUCHVAR > keep.out; echo $?; cat keep.out
sh: empty command (its words expanded to nothing)
2
keep

# --- line length (512 bytes)
$! echo xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx
? *
...

# --- syntax errors
$! echo a | | b
~ sh: .*
? *
$! echo a &&& b
~ sh: .*
? *
$! a=1 echo hi
~ sh: NAME=value before a command .*
? *
