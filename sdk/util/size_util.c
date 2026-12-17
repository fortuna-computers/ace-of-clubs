#include "size_util.h"

#include <errno.h>
#include <string.h>

int size_parse(const char *s, uint32_t *out)
{
    if (s == NULL || *s < '0' || *s > '9') {
        errno = EINVAL;
        return -1;
    }
    uint64_t value = 0;
    for (; *s >= '0' && *s <= '9'; s++) {
        value = value * 10 + (uint64_t)(*s - '0');
        if (value > UINT32_MAX) {
            errno = EINVAL;
            return -1;
        }
    }
    uint32_t shift = 0;
    if (*s == 'K' || *s == 'k')
        shift = 10;
    else if (*s == 'M' || *s == 'm')
        shift = 20;
    if (shift != 0)
        s++;
    if (*s != '\0' || (value << shift) > UINT32_MAX) {
        errno = EINVAL;
        return -1;
    }
    *out = (uint32_t)(value << shift);
    return 0;
}
