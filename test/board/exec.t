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
~ sh: t/e: permission denied \(chmod \+x t/e\?\)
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

# --- #! scripts (16.7b)
$ /sys/tests/shebang.lua a b
~ script\s/sys/tests/shebang.lua
~ arg\s1\sa
~ arg\s2\sb
$ printf '#!/sys/sh/lua\nprint(...)\n' > t/s.lua; chmod +x t/s.lua; t/s.lua x y
~ x\sy
$ t/s.lua; echo $?

0
$ chmod -x t/s.lua; t/s.lua
~ sh: t/s.lua: permission denied \(chmod \+x t/s.lua\?\)
? 126
$ printf '#!/sd/tmp/bt/t/nosuch\n' > t/n.lua; chmod +x t/n.lua; t/n.lua
~ sh: .*no such file
? 127
$ printf '#!/sd/tmp/bt/t/s.lua\n' > t/i.lua; chmod +x t/i.lua t/s.lua; t/i.lua
~ sh: .*not a program
? 126
$ printf '#!/sys/sh/lua -e print(42)\nprint("body")\n' > t/e.lua; chmod +x t/e.lua; t/e.lua
42
body
$ lua -e 'os.execute("/sd/tmp/bt/t/s.lua x")'
x

$ rm -r t

# --- sh looks up executables only (16.7c)
$ mkdir t; cp /sys/sh/echo t/e; chmod -x t/e; cd t; e hi
~ sh: e: command not found
? 127
$ ./e hi
~ sh: \./e: permission denied \(chmod \+x \./e\?\)
? 126
$ chmod +x e; e hi
hi
$ ls -F
e*
$ cd ..
$ cp /sys/sh/ls t/ls; chmod -x t/ls; PATH=/sd/tmp/bt/t:$PATH; ls t | head -1
e
$ PATH=/sys/sh:/sys/wm:/sd/bin
$ rm -r t

# --- /sd/bin is in the default PATH (16.62), after the system folders
$ mkdir -p /sd/bin; cp /sys/tests/hello /sd/bin/hello62; chmod +x /sd/bin/hello62
$ hello62
Hello, world!
argv[0] = "hello62"
$ sh -c 'hello62' | head -1
Hello, world!
$ rm /sd/bin/hello62
