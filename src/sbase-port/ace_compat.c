// Replacements for newlib functions that allocate inside newlib (its own heap,
// not the program's tracked malloc), linked into every sbase tool. Each is the
// POSIX function, written on malloc/realloc.
#include "ace_compat.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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
