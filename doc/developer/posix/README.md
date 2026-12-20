# POSIX and standard C headers

The standard C and POSIX headers a program can use, one page per header. Each
page lists the functions that are supported and the ones that are not, and
describes the functions that behave differently from POSIX.

Only the functions listed here can be linked: a program that uses another
makes the build fail, naming the symbol. The full list is `sdk/symbols.txt`.

- [stdio.h](stdio.md)
- [stdlib.h](stdlib.md)
- [string.h](string.md)
- [ctype.h](ctype.md)
- [math.h](math.md)
- [unistd.h](unistd.md)
- [fcntl.h](fcntl.md)
- [sys/stat.h](sys-stat.md)
- [dirent.h](dirent.md)
- [time.h](time.md)
- [setjmp.h](setjmp.md)
- [signal.h](signal.md)
- [locale.h](locale.md)
- [wchar.h and wctype.h](wchar.md)
- [pwd.h and grp.h](pwd.md)
- [spawn.h and sys/wait.h](spawn.md)
- [poll.h and sys/select.h](poll.md)
- [termios.h and sys/ioctl.h](termios.md)
- [pty.h](pty.md)
- [pthread.h and sched.h](pthread.md)
- [threads.h](threads.md)
- [mqueue.h](mqueue.md)
- [dlfcn.h](dlfcn.md)
- [sys/socket.h](socket.md)
- [netdb.h and arpa/inet.h](netdb.md)
- [sys/utsname.h](utsname.md)
