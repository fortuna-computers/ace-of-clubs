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
