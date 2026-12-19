// mdview_link.c: see mdview_link.h.
#include "mdview_link.h"

#include <ctype.h>
#include <stdbool.h>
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

// A file name (not just an extension) ending in .md, .html or .htm.
static bool ml_is_page(const char *path, size_t n)
{
    static const char *const ext[] = { ".md", ".html", ".htm" };
    for (size_t i = 0; i < sizeof ext / sizeof *ext; i++) {
        size_t e = strlen(ext[i]);
        if (n > e && strncasecmp(path + n - e, ext[i], e) == 0 && path[n - e - 1] != '/')
            return true;
    }
    return false;
}

ml_kind ml_classify(const char *target, size_t *path_len)
{
    if (target[0] == '#')
        return ML_ANCHOR;
    if (has_scheme(target))
        return ML_OTHER;
    size_t n = strcspn(target, "#");
    if (!ml_is_page(target, n))
        return ML_OTHER;
    if (path_len != NULL)
        *path_len = n;
    return ML_MD;
}
