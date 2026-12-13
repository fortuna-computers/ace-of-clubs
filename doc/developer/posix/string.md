# string.h

Strings and memory blocks.

## Functions

**Supported:** `memcpy`, `memmove`, `memset`, `memcmp`, `memchr`, `strlen`, `strnlen`, `strcmp`, `strncmp`, `strcasecmp`, `strncasecmp`, `strcpy`, `strncpy`, `strcat`, `strncat`, `strchr`, `strrchr`, `strstr`, `strspn`, `strcspn`, `strpbrk`, `strdup`, `strerror`, `strcoll`

**Also exported (from `fnmatch.h`):** `fnmatch`

**Not supported:** `strtok`, `strtok_r`, `strsep`, `strndup`, `strlcpy`, `strlcat`, `stpcpy`, `memrchr`, `memccpy`, `strcasestr`, `strsignal`, `strerror_r`

## Different from POSIX

`strdup` allocates with the process's tracked `malloc`; free it with `free`.
