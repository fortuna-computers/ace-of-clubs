# libvterm (tasks 15.1/15.2): vtdump feeds stdin through the terminal emulator
# of sdk/vterm/ and prints the screen (rows, "cursor ROW,COL", with -a the
# runs of cells with a pen). The behavior is host-tested (sdk/vterm/test/);
# this checks the library as built for the board and runs on it.
% timeout 60

# plain text and a line break; an empty row prints as an empty line
$ printf 'hello\r\nworld' | /sys/tests/vtdump 3 10 | sed 's/^$/(empty)/'
hello
world
(empty)
cursor 2,6

# clear, move, write
$ printf '\033[2J\033[3;5Hhi' | /sys/tests/vtdump 5 20 | sed -n '3p;6p'
    hi
cursor 3,7

# wrap and scroll: 25 characters into 3 rows of 10
$ printf 'abcdefghijklmnopqrstuvwxy' | /sys/tests/vtdump 3 10
abcdefghij
klmnopqrst
uvwxy
cursor 3,6
$ printf 'abcdefghijklmnopqrstuvwxy\r\nz\r\nw' | /sys/tests/vtdump 3 10
uvwxy
z
w
cursor 3,2

# UTF-8 and a wide character (a, U+4E2D, b)
$ printf 'a\344\270\255b' | /sys/tests/vtdump 2 10 | sed -n '1p;3p'
a中b
cursor 1,5

# pens
$ printf '\033[1;31mX\033[0mY' | /sys/tests/vtdump -a 1 10
XY
cursor 1,3
attr 1,1-1 bold fg=1
$ printf '\033[38;2;1;2;3mX\033[4;48;5;200mY' | /sys/tests/vtdump -a 1 10 | sed -n '3,4p'
attr 1,1-1 fg=#010203
attr 1,2-2 underline=1 fg=#010203 bg=200

# a 50x160 screen
$ printf x | /sys/tests/vtdump 50 160 | wc -l
~ \s*51

# its cost in memory: -m prints this process's PSRAM bytes
$ /sys/tests/vtdump -m 25 80 </dev/null | grep -c '^mem [0-9]'
1

# errors: usage, exit 2
$ /sys/tests/vtdump 0 10
~ usage: vtdump .*
? 2
$ /sys/tests/vtdump 3
~ usage: vtdump .*
? 2
$ /sys/tests/vtdump 201 10
~ usage: vtdump .*
? 2
$ /sys/tests/vtdump 10 401
~ usage: vtdump .*
? 2
