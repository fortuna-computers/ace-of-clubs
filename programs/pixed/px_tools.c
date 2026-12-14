#include "px_tools.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static const px_rect EMPTY = {0, 0, 0, 0};

// Grows a bounding box one pixel at a time.
typedef struct { int x0, y0, x1, y1; bool any; } bounds;

static void add(bounds *b, int x, int y)
{
    if (!b->any) {
        b->x0 = b->x1 = x;
        b->y0 = b->y1 = y;
        b->any = true;
        return;
    }
    if (x < b->x0) b->x0 = x;
    if (x > b->x1) b->x1 = x;
    if (y < b->y0) b->y0 = y;
    if (y > b->y1) b->y1 = y;
}

static px_rect to_rect(const bounds *b)
{
    if (!b->any)
        return EMPTY;
    return (px_rect){b->x0, b->y0, b->x1 - b->x0 + 1, b->y1 - b->y0 + 1};
}

px_rect px_line(px_image *im, int x0, int y0, int x1, int y1, int color)
{
    bounds b = {0};
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        if (x0 >= 0 && y0 >= 0 && x0 < im->w && y0 < im->h) {
            px_set(im, x0, y0, color);
            add(&b, x0, y0);
        }
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    return to_rect(&b);
}

px_rect px_rectangle(px_image *im, int x0, int y0, int x1, int y1, int color, bool fill)
{
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    int cx0 = x0 < 0 ? 0 : x0, cy0 = y0 < 0 ? 0 : y0;
    int cx1 = x1 >= im->w ? im->w - 1 : x1, cy1 = y1 >= im->h ? im->h - 1 : y1;
    if (cx0 > cx1 || cy0 > cy1)
        return EMPTY;
    for (int y = cy0; y <= cy1; y++)
        for (int x = cx0; x <= cx1; x++)
            if (fill || x == x0 || x == x1 || y == y0 || y == y1)
                px_set(im, x, y, color);
    return (px_rect){cx0, cy0, cx1 - cx0 + 1, cy1 - cy0 + 1};
}

// Scanline fill: pop a seed, widen it to a span, paint it, push the seeds of
// the rows above and below. A heap stack, never recursion.
px_rect px_fill(px_image *im, int x, int y, int color)
{
    int old = px_get(im, x, y);
    color &= 0x0F;
    if (old < 0 || old == color)
        return EMPTY;

    size_t cap = 256, top = 0;
    int *stack = malloc(cap * 2 * sizeof *stack);
    if (!stack)
        return EMPTY;
    bounds b = {0};
    stack[top * 2] = x;
    stack[top * 2 + 1] = y;
    top++;
    while (top) {
        top--;
        int sx = stack[top * 2], sy = stack[top * 2 + 1];
        if (px_get(im, sx, sy) != old)
            continue;
        int l = sx, r = sx;
        while (l > 0 && px_get(im, l - 1, sy) == old) l--;
        while (r < im->w - 1 && px_get(im, r + 1, sy) == old) r++;
        for (int i = l; i <= r; i++)
            px_set(im, i, sy, color);
        add(&b, l, sy);
        add(&b, r, sy);
        for (int dy = -1; dy <= 1; dy += 2) {
            int ny = sy + dy;
            if (ny < 0 || ny >= im->h)
                continue;
            bool in_run = false;
            for (int i = l; i <= r; i++) {
                bool match = px_get(im, i, ny) == old;
                if (match && !in_run) {
                    if (top == cap) {
                        int *bigger = realloc(stack, cap * 2 * 2 * sizeof *stack);
                        if (!bigger) {   // paint what we have; the rest stays
                            free(stack);
                            return to_rect(&b);
                        }
                        stack = bigger;
                        cap *= 2;
                    }
                    stack[top * 2] = i;
                    stack[top * 2 + 1] = ny;
                    top++;
                }
                in_run = match;
            }
        }
    }
    free(stack);
    return to_rect(&b);
}

void px_flip(px_image *im, bool horizontal)
{
    int w = im->w, h = im->h;
    if (horizontal) {
        for (int y = 0; y < h; y++) {
            uint8_t *row = im->pix + (size_t)y * w;
            for (int a = 0, z = w - 1; a < z; a++, z--) {
                uint8_t t = row[a];
                row[a] = row[z];
                row[z] = t;
            }
        }
    } else {
        for (int a = 0, z = h - 1; a < z; a++, z--) {
            uint8_t *ra = im->pix + (size_t)a * w, *rz = im->pix + (size_t)z * w;
            for (int x = 0; x < w; x++) {
                uint8_t t = ra[x];
                ra[x] = rz[x];
                rz[x] = t;
            }
        }
    }
}

int px_canvas_size(px_image *im, int w, int h, int color)
{
    px_image n;
    if (px_image_init(&n, w, h, color) < 0)
        return -1;
    n.transparent = im->transparent;
    int cw = w < im->w ? w : im->w, ch = h < im->h ? h : im->h;
    for (int y = 0; y < ch; y++)
        memcpy(n.pix + (size_t)y * w, im->pix + (size_t)y * im->w, cw);
    free(im->pix);
    *im = n;
    return 0;
}
