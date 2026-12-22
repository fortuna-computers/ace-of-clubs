# Threads (task 6.2): pthreads and C11 <threads.h>. threadtest makes the
# checks inside one process; this file checks how a process with threads
# ends, as the shell sees it. Ctrl-C on busy threads: test_terminal.py.
% timeout 60

$ /sd/tests/threadtest
~ threadtest: \d+ passed, 0 failed

# A worker's exit() ends the whole process, main included (it waits in join).
$ /sd/tests/threadtest exit
? 7
# main's thrd_exit: the process lives until its last thread ends, with 0.
$ /sd/tests/threadtest mainexit
worker done
# A fault in a worker ends the process.
$ /sd/tests/threadtest fault
Segmentation fault
? 139
# main returns while a worker spins: the worker is stopped by force (2 s).
$ /sd/tests/threadtest spin
? 3

# kill on a process whose threads spin: every thread goes, ps counts them
# before.
# the 0.5 s lets the busy threads start
$ lua -e 'P = require("posix") A = require("ace") pid = P.spawn({"/sd/tests/threadtest", "busy", "3"}) P.sleep(0.5) for _, p in ipairs(A.ps()) do if p.pid == pid then print("threads", p.threads) end end P.kill(pid, 9) print(P.wait(pid))'
threads	4
~ \d+\s+137
$ lua -e 'for _, p in ipairs(require("ace").ps()) do if p.name == "threadtest" then print("left", p.pid) end end'

# Internal RAM full (16.52): three processes of 7 threads with 16 KB stacks
# need more internal RAM than the chip has. The stacks that don't fit go to
# PSRAM, so every thread starts, and so does a program started meanwhile.
$ lua -e 'P = require("posix") t = {} for i = 1, 3 do t[i] = P.spawn({"/sd/tests/threadtest", "fill", "7", "3"}) end P.sleep(1) q = P.spawn({"/sys/sh/true"}) print("true", select(2, P.wait(q))) for i = 1, 3 do print("fill", select(2, P.wait(t[i]))) end'
true	0
fill	0
fill	0
fill	0
