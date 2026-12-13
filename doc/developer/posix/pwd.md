# pwd.h and grp.h

User and group databases. There are no user or group names on Ace of Clubs.

## Functions

**Supported:** `getpwuid`, `getpwnam`, `getgrgid`, `getgrnam`

## Different from POSIX

All of them return `NULL`. `ls -l` prints owners as numbers.
