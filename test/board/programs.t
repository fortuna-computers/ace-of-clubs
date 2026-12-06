# The kernel test programs in /rom/tests, and process behavior.
% timeout 60

# --- kernel test programs (each prints a summary line; failures above it)
$ /rom/tests/fdtest
fdtest in /sd/tmp/bt
...
~ fdtest: \d+ passed, 0 failed
$ /rom/tests/pipetest
...
~ pipetest: \d+ passed, 0 failed
$ /rom/tests/acetest
...
~ acetest: \d+ passed, 0 failed
$ /rom/tests/dltest
...
~ dltest: \d+ passed, 0 failed
$ cd /rom/tests; dltest | tail -n 1; cd /sd/tmp/bt
~ dltest: \d+ passed, 0 failed

# --- exit codes the kernel gives
$ /rom/tests/pipetest broken; echo $?
writing to a pipe no one reads...
141
$ /rom/tests/leak free; echo $?
...
134
$ /rom/tests/leak 0 leaked.txt; echo $?
...
0
$ rm leaked.txt; echo $?
0
$ /rom/tests/fdtest leave; ls fdtest.left; rm fdtest.left; echo $?
~ opened fd \d+ and leaving it open
fdtest.left
0

# --- stdin, arguments
$ printf 'abc\nxyz\n\nnot read\n' > in.txt; /rom/tests/upper < in.txt
ABC
XYZ
$ printf 'pipe\n' | /rom/tests/upper
PIPE
$ /rom/tests/count 3
1
2
3
$ /rom/tests/count; echo $?
usage: count N   (N a whole number, 1 or more)
1
$ /rom/tests/hello 'a b' c | tail -n 1
~ argv\[\d\] = "c"

# --- many processes: a long pipeline, background jobs, memory comes back
$ seq 1 50 | cat | cat | cat | cat | cat | cat | wc -l
~ \s*50
$ /rom/tests/count 2 > c1 & /rom/tests/count 2 > c2 &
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
$ /rom/tests/count 30 > /dev/null &
~ \[\d+\]
$ sleep 1; jobs
~ \[\d+\] running  /rom/tests/count 30
