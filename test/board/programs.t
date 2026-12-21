# The kernel test programs in /sd/tests, and process behavior.
% timeout 60

# --- kernel test programs (each prints a summary line; failures above it)
$ /sd/tests/fdtest
fdtest in /sd/tmp/bt
...
~ fdtest: \d+ passed, 0 failed
$ /sd/tests/pipetest
...
~ pipetest: \d+ passed, 0 failed
$ /sd/tests/acetest
...
~ acetest: \d+ passed, 0 failed
$ /sd/tests/dltest
...
~ dltest: \d+ passed, 0 failed
$ cd /sd/tests; dltest | tail -n 1; cd /sd/tmp/bt
~ dltest: \d+ passed, 0 failed
# A program that needs a library missing from /sys/lib does not start (16.58a).
$ /sd/tests/dlmissing; echo $?
sh: /sd/tests/dlmissing: no such file
127

# --- exit codes the kernel gives
$ /sd/tests/pipetest broken; echo $?
writing to a pipe no one reads...
141
$ /sd/tests/leak free; echo $?
...
134
$ /sd/tests/leak 0 leaked.txt; echo $?
...
0
$ rm leaked.txt; echo $?
0
$ /sd/tests/fdtest leave; ls fdtest.left; rm fdtest.left; echo $?
~ opened fd \d+ and leaving it open
fdtest.left
0

# --- stdin, arguments
$ printf 'abc\nxyz\n\nnot read\n' > in.txt; /sd/tests/upper < in.txt
ABC
XYZ
$ printf 'pipe\n' | /sd/tests/upper
PIPE
$ /sd/tests/count 3
1
2
3
$ /sd/tests/count; echo $?
usage: count N   (N a whole number, 1 or more)
1
$ /sd/tests/hello 'a b' c | tail -n 1
~ argv\[\d\] = "c"

# --- many processes: a long pipeline, background jobs, memory comes back
$ seq 1 50 | cat | cat | cat | cat | cat | cat | wc -l
~ \s*50
$ /sd/tests/count 2 > c1 & /sd/tests/count 2 > c2 &
~ \[\d+\]
~ \[\d+\]
$ lua /sd/tests/bt.lua -t 15 wait-file c1 2; lua /sd/tests/bt.lua -t 15 wait-file c2 2; cat c1 c2
1
2
1
2
$ sh -c 'sh -c "sh -c \"echo nested\""'
nested

# --- jobs (kill() itself is checked by acetest)
$ /sd/tests/count 30 > /dev/null &
~ \[\d+\]
$ jobs
~ \[\d+\] running  /sd/tests/count 30

# --- reboot and halt exist (they run in test_destructive.py)
$ reboot -h; echo $?
usage: reboot
2
$ halt -h; echo $?
usage: halt
2
