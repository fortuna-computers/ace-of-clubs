// iv_core.c: see iv_core.h.
#include "iv_core.h"

#include <string.h>
#include <strings.h>

static const char *const IMAGE_EXT[] = { "png", "jpg", "jpeg", "gif", "bmp", "fvb" };

static bool has_fvb_gz(const char *name)
{
    size_t len = strlen(name);
    return len >= 7 && strcasecmp(name + len - 7, ".fvb.gz") == 0;
}

bool iv_is_image(const char *name)
{
    if (has_fvb_gz(name))
        return true;
    const char *dot = strrchr(name, '.');
    if (dot == NULL)
        return false;
    for (size_t i = 0; i < sizeof IMAGE_EXT / sizeof *IMAGE_EXT; i++)
        if (strcasecmp(dot + 1, IMAGE_EXT[i]) == 0)
            return true;
    return false;
}

bool iv_is_fvb(const char *name)
{
    const char *dot = strrchr(name, '.');
    return has_fvb_gz(name) || (dot != NULL && strcasecmp(dot + 1, "fvb") == 0);
}

// A total order: names that differ only in case still sort the same way every time.
static int order(const char *a, const char *b)
{
    int r = strcasecmp(a, b);
    return r != 0 ? r : strcmp(a, b);
}

const char *iv_neighbor(const char *const *names, int n, const char *cur, int dir)
{
    const char *best = NULL;   // the closest image past cur in the direction asked
    const char *edge = NULL;   // the first (dir > 0) or last (dir < 0) image overall, for the wrap
    for (int i = 0; i < n; i++) {
        const char *s = names[i];
        if (!iv_is_image(s))
            continue;
        if (edge == NULL || (dir > 0 ? order(s, edge) < 0 : order(s, edge) > 0))
            edge = s;
        int c = order(s, cur);
        if (dir > 0 ? c > 0 : c < 0) {
            if (best == NULL || (dir > 0 ? order(s, best) < 0 : order(s, best) > 0))
                best = s;
        }
    }
    return best != NULL ? best : edge;
}

void iv_center(int w, int h, int box_w, int box_h, int *x, int *y)
{
    *x = box_w > w ? (box_w - w) / 2 : 0;
    *y = box_h > h ? (box_h - h) / 2 : 0;
}
