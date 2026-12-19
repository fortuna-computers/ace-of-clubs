# dfrotz (task 14.28b): Frotz's dumb front end on the vendored core. The compliance test
# czech.z5 (/sd/tests), a story from /sys/zcode, save and restore, the errors. No card needed.
% timeout 60

$ dfrotz -h
? 1
~ .*requires an argument.*
~ FROTZ V\d+\.\d+ - Dumb interface\.
...

# --- the Z-machine compliance test: every opcode check passes
$ dfrotz -m -p -q /sd/tests/czech.z5 < /dev/null | grep -E '^(Passed|Performed|Didn)'
Performed 425 tests.
Passed: 406, Failed: 0, Print tests: 19
Didn't crash: hooray!

# --- a shipped story: the first room, then inventory, quit
$ printf 'inventory\nquit\ny\n' | dfrotz -m -p -q /sys/zcode/905.z5 | grep -E 'Bedroom \(in bed\)|gold watch|^Bedroom'
Bedroom (in bed)
~   a gold watch \(being worn\)

# --- save, change the state, restore it
$ rm -f /sd/tmp/bt/t.qzl
$ printf 'inventory\nsave\n/sd/tmp/bt/t.qzl\nquit\ny\n' | dfrotz -m -p -q /sys/zcode/905.z5 | grep -c 'Ok\.'
1
$ ls /sd/tmp/bt/t.qzl
/sd/tmp/bt/t.qzl
$ printf 'restore\n/sd/tmp/bt/t.qzl\nquit\ny\n' | dfrotz -m -p -q /sys/zcode/905.z5 | grep -c 'Ok\.'
1
$ printf 'restore\n/sd/tmp/bt/nosuch.qzl\nquit\ny\n' | dfrotz -m -p -q /sys/zcode/905.z5 | grep -c 'Ok\.'
0
? 1

# --- a missing story: the error on stderr, status 1
$ dfrotz /sd/tmp/bt/nosuch.z5
Using normal formatting.
Loading /sd/tmp/bt/nosuch.z5.
\
Fatal error: Cannot open story file
? 1
