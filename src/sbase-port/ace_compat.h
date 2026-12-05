// Port header for sbase: included into every sbase file (-include), to fill
// the gaps in newlib's headers. See doc/modules/apps/coreutils.md.
#pragma once

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>

#ifndef SSIZE_MAX
#define SSIZE_MAX INT_MAX   // ssize_t is int on this chip
#endif
#ifndef _POSIX_ARG_MAX
#define _POSIX_ARG_MAX 4096
#endif
#ifndef UTIME_NOW
#define UTIME_NOW  ((1l << 30) - 1l)
#endif
#ifndef UTIME_OMIT
#define UTIME_OMIT ((1l << 30) - 2l)
#endif

// newlib has them only as __getline/__getdelim, undeclared. Our own versions
// (ace_compat.c) allocate with the program's malloc, so the kernel tracks the
// memory and frees it when the process ends. Same for strndup, which newlib
// would allocate from its own heap.
ssize_t getdelim(char **line, size_t *size, int delim, FILE *fp);
ssize_t getline(char **line, size_t *size, FILE *fp);
char *strndup(const char *s, size_t n);

// Declared by newlib only for other targets. A tool that reaches one gets a
// link-time check against the kernel's exports (symbols.txt), as usual.
int mknod(const char *path, mode_t mode, dev_t dev);
#include <sys/stat.h>
int lstat(const char *restrict path, struct stat *restrict st);
