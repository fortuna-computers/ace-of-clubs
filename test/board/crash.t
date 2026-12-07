# Crash isolation (task 6.1): a CPU fault in a program ends only that
# process, with 128 + the Unix signal, and sh names it. Every test below
# would have restarted the chip before. /sys/tests/crash makes the faults.

$ /sys/tests/crash read
Segmentation fault
? 139
$ /sys/tests/crash write
Segmentation fault
? 139
$ /sys/tests/crash call
Segmentation fault
? 139
$ /sys/tests/crash jump
Segmentation fault
? 139
$ /sys/tests/crash illegal
Illegal instruction
? 132
$ /sys/tests/crash divide
Floating point exception
? 136
$ /sys/tests/crash bus
Bus error
? 135
# A fault inside a ROM C library function the program called.
$ /sys/tests/crash strlen
Segmentation fault
? 139
$ /sys/tests/crash deep
Segmentation fault
? 139

# What a faulted process owned comes back: its open file is flushed and
# closed (it can be read and removed).
$ /sys/tests/crash leak
Segmentation fault
? 139
$ cat crash.left; rm crash.left; echo $?
written before the fault
0

# In a pipeline only the faulting command ends; the others go on. sh
# names the fault only when it is the pipeline's status (the last command).
$ /sys/tests/crash read | echo after
after
$ echo before | /sys/tests/crash read; echo $?
Segmentation fault
139

# As a background job: sh's notice at the next prompt names the fault.
$! /sys/tests/crash read & sleep 1
~ \[\d+\]
~ \[\d+\] segmentation fault  /sys/tests/crash read

# The shell and the system are fine afterwards.
$ /sys/tests/hello
Hello, world!
argv[0] = "/sys/tests/hello"
