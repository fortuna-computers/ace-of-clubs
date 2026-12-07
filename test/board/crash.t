# Crash isolation (task 6.1): a CPU fault in a program ends only that
# process, with 128 + the Unix signal, and sh names it. Every test below
# would have restarted the chip before. /bin/tests/crash makes the faults.

$ /bin/tests/crash read
Segmentation fault
? 139
$ /bin/tests/crash write
Segmentation fault
? 139
$ /bin/tests/crash call
Segmentation fault
? 139
$ /bin/tests/crash jump
Segmentation fault
? 139
$ /bin/tests/crash illegal
Illegal instruction
? 132
$ /bin/tests/crash divide
Floating point exception
? 136
$ /bin/tests/crash bus
Bus error
? 135
# A fault inside a ROM C library function the program called.
$ /bin/tests/crash strlen
Segmentation fault
? 139
$ /bin/tests/crash deep
Segmentation fault
? 139

# What a faulted process owned comes back: its open file is flushed and
# closed (it can be read and removed).
$ /bin/tests/crash leak
Segmentation fault
? 139
$ cat crash.left; rm crash.left; echo $?
written before the fault
0

# In a pipeline only the faulting command ends; the others go on. sh
# names the fault only when it is the pipeline's status (the last command).
$ /bin/tests/crash read | echo after
after
$ echo before | /bin/tests/crash read; echo $?
Segmentation fault
139

# As a background job: sh's notice at the next prompt names the fault.
$! /bin/tests/crash read & sleep 1
~ \[\d+\]
~ \[\d+\] segmentation fault  /bin/tests/crash read

# The shell and the system are fine afterwards.
$ /bin/tests/hello
Hello, world!
argv[0] = "/bin/tests/hello"
