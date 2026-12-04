// Path handling, see kshell_path.h.
#include "kshell_path.h"

#include <string.h>

// Apply each '/'-separated component of path to out, which holds len bytes
// of a clean path ("" stands for the root). False if out runs out of room.
static bool apply(const char *path, char *out, size_t size, size_t *len)
{
    const char *p = path;
    while (*p != '\0') {
        while (*p == '/')
            p++;
        const char *start = p;
        while (*p != '\0' && *p != '/')
            p++;
        size_t n = (size_t)(p - start);

        if (n == 0 || (n == 1 && start[0] == '.'))
            continue;
        if (n == 2 && start[0] == '.' && start[1] == '.') {
            while (*len > 0 && out[*len - 1] != '/')
                (*len)--;
            if (*len > 0)
                (*len)--;   // drop the '/' too
            continue;
        }
        if (*len + 1 + n + 1 > size)
            return false;
        out[(*len)++] = '/';
        memcpy(out + *len, start, n);
        *len += n;
    }
    return true;
}

bool kshell_path_resolve(const char *cwd, const char *path, char *out, size_t size)
{
    if (size < 2)
        return false;
    size_t len = 0;
    if (path[0] != '/' && !apply(cwd, out, size, &len))
        return false;
    if (!apply(path, out, size, &len))
        return false;
    if (len == 0)
        out[len++] = '/';
    out[len] = '\0';
    return true;
}
