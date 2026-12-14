#include "px_text.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "px_image.h"

static const char *number(const char *s, int *v)
{
    if (!isdigit((unsigned char)*s))
        return NULL;
    long n = 0;
    while (isdigit((unsigned char)*s)) {
        n = n * 10 + (*s++ - '0');
        if (n > 100000)
            n = 100000;   // keep going, but it will fail the range check
    }
    *v = (int)n;
    return s;
}

int px_parse_size(const char *s, int *w, int *h)
{
    int a, b;
    while (isspace((unsigned char)*s)) s++;
    if (!(s = number(s, &a))) return -1;
    while (isspace((unsigned char)*s)) s++;
    if (*s != 'x' && *s != 'X') return -1;
    s++;
    while (isspace((unsigned char)*s)) s++;
    if (!(s = number(s, &b))) return -1;
    while (isspace((unsigned char)*s)) s++;
    if (*s) return -1;
    if (a < 1 || a > PX_MAX_W || b < 1 || b > PX_MAX_H) return -1;
    *w = a;
    *h = b;
    return 0;
}

int px_fit_zoom(int img_w, int img_h, int view_w, int view_h)
{
    for (int z = 16; z > 1; z /= 2)
        if (img_w * z <= view_w && img_h * z <= view_h)
            return z;
    return 1;
}

void px_status(char *out, size_t size, int x, int y, int color, int w, int h, int zoom)
{
    if (x < 0)
        snprintf(out, size, "  | %dx%d | %dx", w, h, zoom);
    else
        snprintf(out, size, "%d, %d | color %d | %dx%d | %dx", x, y, color, w, h, zoom);
}

void px_title(char *out, size_t size, const char *path, bool modified)
{
    const char *name = "Untitled";
    if (path && *path) {
        const char *slash = strrchr(path, '/');
        name = slash ? slash + 1 : path;
        if (!*name)
            name = "Untitled";
    }
    snprintf(out, size, "%s%s - Pixel Editor", modified ? "*" : "", name);
}
