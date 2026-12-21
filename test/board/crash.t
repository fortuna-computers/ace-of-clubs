# Crash isolation (task 6.1): a CPU fault in a program ends only that
# process, with 128 + the Unix signal, and sh names it. Every test below
# would have restarted the chip before. /sd/tests/crash makes the faults.

$ /sd/tests/crash read
Segmentation fault
? 139
$ /sd/tests/crash write
Segmentation fault
? 139
$ /sd/tests/crash call
Segmentation fault
? 139
$ /sd/tests/crash jump
Segmentation fault
? 139
$ /sd/tests/crash illegal
Illegal instruction
? 132
$ /sd/tests/crash divide
Floating point exception
? 136
$ /sd/tests/crash bus
Bus error
? 135
# A fault inside a ROM C library function the program called.
$ /sd/tests/crash strlen
Segmentation fault
? 139
$ /sd/tests/crash deep
Segmentation fault
? 139

# What a faulted process owned comes back: its open file is flushed and
# closed (it can be read and removed).
$ /sd/tests/crash leak
Segmentation fault
? 139
$ cat crash.left; rm crash.left; echo $?
written before the fault
0

# In a pipeline only the faulting command ends; the others go on. sh
# names the fault only when it is the pipeline's status (the last command).
$ /sd/tests/crash read | echo after
after
$ echo before | /sd/tests/crash read; echo $?
Segmentation fault
139

# As a background job: sh's notice at the next prompt names the fault.
# nothing observable says the fault happened yet: the sleep stays
$! /sd/tests/crash read & sleep 1
~ \[\d+\]
~ \[\d+\] segmentation fault  /sd/tests/crash read

# The shell and the system are fine afterwards.
$ /sd/tests/hello
Hello, world!
argv[0] = "/sd/tests/hello"
