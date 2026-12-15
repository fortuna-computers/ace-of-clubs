#include "proc_shebang.h"

#include <errno.h>
#include <string.h>

static int blank(char c)
{
    return c == ' ' || c == '\t';
}

int proc_shebang_parse(const char *head, size_t n, char interp[PROC_SHEBANG_MAX],
                       char arg[PROC_SHEBANG_MAX])
{
    interp[0] = arg[0] = '\0';
    if (n < 2 || head[0] != '#' || head[1] != '!')
        return 0;
    // The line: up to '\n' (or the end of a short file), at most 127 bytes after "#!".
    size_t len = 0;
    while (2 + len < n && head[2 + len] != '\n')
        len++;
    if (len > PROC_SHEBANG_MAX - 1 || (2 + len >= n && n >= PROC_SHEBANG_HEAD))
        return -ENOEXEC;
    const char *p = head + 2, *end = p + len;
    while (end > p && (blank(end[-1]) || end[-1] == '\r'))
        end--;
    while (p < end && blank(*p))
        p++;
    const char *word = p;
    while (p < end && !blank(*p))
        p++;
    if (p == word)
        return -ENOEXEC;
    memcpy(interp, word, (size_t)(p - word));
    interp[p - word] = '\0';
    while (p < end && blank(*p))
        p++;
    memcpy(arg, p, (size_t)(end - p));
    arg[end - p] = '\0';
    return 1;
}
