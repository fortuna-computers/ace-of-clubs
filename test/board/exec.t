# The executable bit (16.7a): FAT's System attribute is the execute bit and
# its read-only attribute clears the write bits; on /sys a file is
# executable when it is an ELF file or a #! script. chmod sets the bits, spawn
# refuses a file without the execute bit (EACCES), access() follows them.

# --- a copied program keeps its execute bit (cp creates with the source's mode)
$ mkdir t; cp /sys/sh/echo t/e; ls -l t/e
~ -rwxr-xr-x .* t/e
$ t/e hi
hi

# --- chmod -x: the file no longer runs
$ chmod -x t/e; ls -l t/e
~ -rw-r--r-- .* t/e
$ t/e hi
~ sh: t/e: Permission denied
? 126
$ chmod +x t/e; t/e back
back

# --- octal modes and the write bit
$ chmod 644 t/e; ls -l t/e
~ -rw-r--r-- .* t/e
$ chmod 755 t/e; ls -l t/e
~ -rwxr-xr-x .* t/e
$ chmod a-w t/e; ls -l t/e
~ -r-xr-xr-x .* t/e
$ echo x > t/e
~ sh: .*
? *
$ test -w t/e; echo $?
1
$ chmod u+w t/e; ls -l t/e; test -w t/e; echo $?
~ -rwxr-xr-x .* t/e
0

# --- new files are not executable; folders are
$ echo x > t/new; ls -l t/new
~ -rw-r--r-- .* t/new
$ test -x t/new; echo $?
1
$ test -x t/e; echo $?
0
$ test -x t; echo $?
0
$ chmod +x t; echo $?
0

# --- /sys: programs are executable, the rest is not; nothing changes
$ ls -l /sys/sh/ls
~ -r-xr-xr-x .* /sys/sh/ls
$ ls -l /sys/README
~ -r--r--r-- .* /sys/README
$ test -w /sys/README; echo $?
1
$ test -x /sys/README; echo $?
1
$ chmod +x /sys/README
chmod: chmod /sys/README: Read-only file system
? 1
$ chmod +x /sys/nosuch
~ chmod: .*nosuch: No such file or directory
? 1

$ rm -r t
