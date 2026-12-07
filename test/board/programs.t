# The kernel test programs in /bin/tests, and process behavior.
% timeout 60

# --- kernel test programs (each prints a summary line; failures above it)
$ /bin/tests/fdtest
fdtest in /sd/tmp/bt
...
~ fdtest: \d+ passed, 0 failed
$ /bin/tests/pipetest
...
~ pipetest: \d+ passed, 0 failed
$ /bin/tests/acetest
...
~ acetest: \d+ passed, 0 failed
$ /bin/tests/dltest
...
~ dltest: \d+ passed, 0 failed
$ cd /bin/tests; dltest | tail -n 1; cd /sd/tmp/bt
~ dltest: \d+ passed, 0 failed

# --- exit codes the kernel gives
$ /bin/tests/pipetest broken; echo $?
writing to a pipe no one reads...
141
$ /bin/tests/leak free; echo $?
...
134
$ /bin/tests/leak 0 leaked.txt; echo $?
...
0
$ rm leaked.txt; echo $?
0
$ /bin/tests/fdtest leave; ls fdtest.left; rm fdtest.left; echo $?
~ opened fd \d+ and leaving it open
fdtest.left
0

# --- stdin, arguments
$ printf 'abc\nxyz\n\nnot read\n' > in.txt; /bin/tests/upper < in.txt
ABC
XYZ
$ printf 'pipe\n' | /bin/tests/upper
PIPE
$ /bin/tests/count 3
1
2
3
$ /bin/tests/count; echo $?
usage: count N   (N a whole number, 1 or more)
1
$ /bin/tests/hello 'a b' c | tail -n 1
~ argv\[\d\] = "c"

# --- many processes: a long pipeline, background jobs, memory comes back
$ seq 1 50 | cat | cat | cat | cat | cat | cat | wc -l
~ \s*50
$ /bin/tests/count 2 > c1 & /bin/tests/count 2 > c2 &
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
$ /bin/tests/count 30 > /dev/null &
~ \[\d+\]
$ sleep 1; jobs
~ \[\d+\] running  /bin/tests/count 30
