# The kernel test programs in /sys/tests, and process behavior.
% timeout 60

# --- kernel test programs (each prints a summary line; failures above it)
$ /sys/tests/fdtest
fdtest in /sd/tmp/bt
...
~ fdtest: \d+ passed, 0 failed
$ /sys/tests/pipetest
...
~ pipetest: \d+ passed, 0 failed
$ /sys/tests/acetest
...
~ acetest: \d+ passed, 0 failed
$ /sys/tests/dltest
...
~ dltest: \d+ passed, 0 failed
$ cd /sys/tests; dltest | tail -n 1; cd /sd/tmp/bt
~ dltest: \d+ passed, 0 failed
# A program that needs a library missing from /sys/lib does not start (16.58a).
$ /sys/tests/dlmissing; echo $?
sh: /sys/tests/dlmissing: no such file
127

# --- exit codes the kernel gives
$ /sys/tests/pipetest broken; echo $?
writing to a pipe no one reads...
141
$ /sys/tests/leak free; echo $?
...
134
$ /sys/tests/leak 0 leaked.txt; echo $?
...
0
$ rm leaked.txt; echo $?
0
$ /sys/tests/fdtest leave; ls fdtest.left; rm fdtest.left; echo $?
~ opened fd \d+ and leaving it open
fdtest.left
0

# --- stdin, arguments
$ printf 'abc\nxyz\n\nnot read\n' > in.txt; /sys/tests/upper < in.txt
ABC
XYZ
$ printf 'pipe\n' | /sys/tests/upper
PIPE
$ /sys/tests/count 3
1
2
3
$ /sys/tests/count; echo $?
usage: count N   (N a whole number, 1 or more)
1
$ /sys/tests/hello 'a b' c | tail -n 1
~ argv\[\d\] = "c"

# --- many processes: a long pipeline, background jobs, memory comes back
$ seq 1 50 | cat | cat | cat | cat | cat | cat | wc -l
~ \s*50
$ /sys/tests/count 2 > c1 & /sys/tests/count 2 > c2 &
~ \[\d+\]
~ \[\d+\]
$ sleep 3; cat c1 c2
1
2
1
2
$ sh -c 'sh -c "sh -c \"echo nested\""'
nested

# --- jobs (kill() itself is checked by acetest)
$ /sys/tests/count 30 > /dev/null &
~ \[\d+\]
$ sleep 1; jobs
~ \[\d+\] running  /sys/tests/count 30

# --- reboot and halt exist (they run in test_destructive.py)
$ reboot -h; echo $?
usage: reboot
2
$ halt -h; echo $?
usage: halt
2
