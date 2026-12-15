#include "path_util.h"

#include <string.h>

const char *path_base(const char *path)
{
    const char *s = strrchr(path, '/');
    return s != NULL && s[1] != '\0' ? s + 1 : path;
}
