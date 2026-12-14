// mdview_link.c: see mdview_link.h.
#include "mdview_link.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

// "scheme:" at the start: letters, then a colon ("https:", "mailto:").
static int has_scheme(const char *s)
{
    size_t i = 0;
    while (isalpha((unsigned char)s[i]))
        i++;
    return i > 0 && s[i] == ':';
}

ml_kind ml_classify(const char *target, size_t *path_len)
{
    if (target[0] == '#')
        return ML_ANCHOR;
    if (has_scheme(target))
        return ML_OTHER;
    size_t n = strcspn(target, "#");
    if (n < 4 || strncasecmp(target + n - 3, ".md", 3) != 0 || target[n - 4] == '/')
        return ML_OTHER;
    if (path_len != NULL)
        *path_len = n;
    return ML_MD;
}
