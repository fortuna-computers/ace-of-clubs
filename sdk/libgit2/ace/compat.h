/* Compat shims for libgit2 on the Ace (task 14.24b): declarations of the C
 * functions libgit2 calls that the kernel does not export, and PCRE2's build
 * settings. Included into every libgit2 source with -include, so upstream
 * files stay unchanged; the bodies are in compat.c. See README.ace. */
#ifndef ACE_LIBGIT2_COMPAT_H
#define ACE_LIBGIT2_COMPAT_H

#include "pcre2_config.h"

#include <sys/types.h>
#include <sys/stat.h>

/* The kernel exports lstat (FAT has no links: it is stat), but newlib's
 * <sys/stat.h> declares it only for a few targets. */
int lstat(const char *restrict path, struct stat *restrict buf);

/* Shims in compat.c: the kernel has none of these. */
struct passwd;
struct timeval;
struct timespec;
ssize_t pread(int fd, void *buf, size_t n, off_t offset);
ssize_t pwrite(int fd, const void *buf, size_t n, off_t offset);
int futimens(int fd, const struct timespec times[2]);
int utimes(const char *path, const struct timeval times[2]);
int link(const char *from, const char *to);
uid_t getuid(void);
uid_t geteuid(void);
gid_t getgid(void);
pid_t getppid(void);
pid_t getpgid(pid_t pid);
pid_t getsid(pid_t pid);
int getpwuid_r(uid_t uid, struct passwd *pwd, char *buf, size_t size, struct passwd **result);
void __assert_func(const char *file, int line, const char *func, const char *expr);

#endif
