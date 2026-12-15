// Replacements for newlib functions that allocate inside newlib (its own heap,
// not the program's tracked malloc), linked into every sbase tool. Each is the
// POSIX function, written on malloc/realloc.
#include "ace_compat.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

char *strndup(const char *s, size_t n)
{
    size_t len = strnlen(s, n);
    char *copy = malloc(len + 1);
    if (copy == NULL)
        return NULL;
    memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

ssize_t getdelim(char **line, size_t *size, int delim, FILE *fp)
{
    if (line == NULL || size == NULL || fp == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (*line == NULL || *size == 0) {
        *size = 128;
        char *fresh = realloc(*line, *size);
        if (fresh == NULL)
            return -1;
        *line = fresh;
    }

    size_t len = 0;
    int c;
    while ((c = getc(fp)) != EOF) {
        if (len + 2 > *size) {   // room for this byte and the final NUL
            size_t bigger = *size * 2;
            char *grown = realloc(*line, bigger);
            if (grown == NULL)
                return -1;
            *line = grown;
            *size = bigger;
        }
        (*line)[len++] = (char)c;
        if (c == delim)
            break;
    }
    if (len == 0)
        return -1;   // end of file or read error, nothing read
    (*line)[len] = '\0';
    return (ssize_t)len;
}

ssize_t getline(char **line, size_t *size, FILE *fp)
{
    return getdelim(line, size, '\n', fp);
}

// tsearch: newlib's allocates its nodes with its own malloc, which the
// kernel does not track. A plain unbalanced binary tree on the program's
// malloc; du, its one user, looks up made-up inode numbers, which come in
// no particular order. The node's first member is the key, as POSIX asks.
struct tnode {
    const void *key;
    struct tnode *left, *right;
};

void *tsearch(const void *key, void **rootp, int (*compar)(const void *, const void *))
{
    if (rootp == NULL)
        return NULL;
    struct tnode **link = (struct tnode **)rootp;
    while (*link != NULL) {
        int c = compar(key, (*link)->key);
        if (c == 0)
            return *link;
        link = c < 0 ? &(*link)->left : &(*link)->right;
    }
    struct tnode *node = malloc(sizeof *node);
    if (node == NULL)
        return NULL;
    *node = (struct tnode){ .key = key };
    *link = node;
    return node;
}

// strptime: newlib's reads each number with no width limit, so the
// all-digit dates of touch -t ("202001021530") cannot parse. This one reads
// at most the field's width of digits, as glibc and musl do, and knows only
// the numeric fields sbase uses (touch): %Y %y %m %d %H %M %S and %%.
// Anything else in the format must match itself. NULL on a mismatch.
static const char *read_field(const char *s, int width, int min, int max, int *out)
{
    int value = 0, digits = 0;
    while (digits < width && *s >= '0' && *s <= '9') {
        value = value * 10 + (*s++ - '0');
        digits++;
    }
    if (digits == 0 || value < min || value > max)
        return NULL;
    *out = value;
    return s;
}

char *strptime(const char *s, const char *format, struct tm *tm)
{
    for (; *format != '\0' && s != NULL; format++) {
        if (*format != '%') {
            if (*s++ != *format)
                return NULL;
            continue;
        }
        int v;
        switch (*++format) {
        case 'Y':
            if ((s = read_field(s, 4, 0, 9999, &v)) != NULL)
                tm->tm_year = v - 1900;
            break;
        case 'y':   // POSIX: 69..99 are 1969..1999, 00..68 are 2000..2068
            if ((s = read_field(s, 2, 0, 99, &v)) != NULL)
                tm->tm_year = v < 69 ? v + 100 : v;
            break;
        case 'm':
            if ((s = read_field(s, 2, 1, 12, &v)) != NULL)
                tm->tm_mon = v - 1;
            break;
        case 'd':
            s = read_field(s, 2, 1, 31, &tm->tm_mday);
            break;
        case 'H':
            s = read_field(s, 2, 0, 23, &tm->tm_hour);
            break;
        case 'M':
            s = read_field(s, 2, 0, 59, &tm->tm_min);
            break;
        case 'S':
            s = read_field(s, 2, 0, 60, &tm->tm_sec);
            break;
        case '%':
            if (*s++ != '%')
                return NULL;
            break;
        default:
            return NULL;
        }
    }
    return (char *)s;
}

// POSIX basename: the last part of path, trailing slashes dropped ("/" for
// the root, "." for an empty path).
char *basename(char *path)
{
    if (path == NULL || path[0] == '\0')
        return ".";
    size_t end = strlen(path);
    while (end > 1 && path[end - 1] == '/')
        end--;
    path[end] = '\0';
    if (end == 1 && path[0] == '/')
        return path;
    char *slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

// POSIX dirname: path without its last part ("." when it has no directory,
// "/" when the directory is the root).
char *dirname(char *path)
{
    if (path == NULL || path[0] == '\0')
        return ".";
    size_t end = strlen(path);
    while (end > 1 && path[end - 1] == '/')   // trailing slashes
        end--;
    while (end > 0 && path[end - 1] != '/')   // the last part
        end--;
    if (end == 0)
        return ".";
    while (end > 1 && path[end - 1] == '/')   // slashes before it
        end--;
    path[end] = '\0';
    return path;
}

// sbase's error printing (libutil/eprintf.c, left out of the build), with one
// change: errno is read before anything is written. newlib's stream flush
// resets errno, so upstream's closing perror(NULL) prints "Success".
#include <stdarg.h>

char *argv0;

void xvprintf(const char *fmt, va_list ap)
{
    int saved_errno = errno;
    if (argv0 && strncmp(fmt, "usage", strlen("usage")))
        fprintf(stderr, "%s: ", argv0);
    vfprintf(stderr, fmt, ap);
    if (fmt[0] && fmt[strlen(fmt) - 1] == ':')
        fprintf(stderr, " %s\n", strerror(saved_errno));
}

void eprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    xvprintf(fmt, ap);
    va_end(ap);
    exit(1);
}

void enprintf(int status, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    xvprintf(fmt, ap);
    va_end(ap);
    exit(status);
}

void weprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    xvprintf(fmt, ap);
    va_end(ap);
}

// One user, as with chown: every file is ours.
uid_t getuid(void)
{
    return 0;
}

// FAT has no hard links (the kernel's symlink fails with EPERM too).
int link(const char *oldpath, const char *newpath)
{
    (void)oldpath;
    (void)newpath;
    errno = EPERM;
    return -1;
}
