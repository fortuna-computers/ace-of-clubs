// Drawing (task 9.17a): each call appends one card command (<fortuna_client.h>)
// to the frame's buffer; the buffer goes to the backend as one batch after
// draw() or on game_flush. A frame past WM_BATCH_MAX is sent in pieces.
#include "game_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *buf;
static size_t len, cap;

// Room for n more bytes: the buffer's free part, or NULL (logged).
static uint8_t *reserve(size_t n)
{
    if (n > WM_BATCH_MAX) {
        fprintf(stderr, "game: a %zu-byte command is over the %d-byte batch\n", n, WM_BATCH_MAX);
        return NULL;
    }
    if (len + n > WM_BATCH_MAX && gdraw_flush() < 0)
        return NULL;
    if (len + n > cap) {
        size_t want = cap ? cap : 4096;
        while (want < len + n)
            want *= 2;
        if (want > WM_BATCH_MAX)
            want = WM_BATCH_MAX;
        uint8_t *p = realloc(buf, want);
        if (p == NULL) {
            fprintf(stderr, "game: no memory for the frame (%zu bytes)\n", want);
            return NULL;
        }
        buf = p;
        cap = want;
    }
    return buf + len;
}

// Account for a command the fc_* call wrote at buf + len.
static void wrote(int n)
{
    if (n > 0)
        len += (size_t)n;
}

int gdraw_flush(void)
{
    if (len == 0)
        return 0;
    int r = gb_draw(buf, len);
    len = 0;   // sent or not, the frame is gone: the next one starts empty
    if (r < 0) {
        int err = errno;
        fprintf(stderr, "game: drawing failed: %s\n", strerror(err));
        errno = err;
        return -1;
    }
    return 0;
}

void gdraw_reset(void)
{
    free(buf);
    buf = NULL;
    len = cap = 0;
}

int game_flush(void)
{
    return gdraw_flush();
}

void game_clear(uint8_t color)
{
    if (reserve(2))
        wrote(fc_clear(buf + len, cap - len, color));
}

void game_pixel(int x, int y, uint8_t color)
{
    if (reserve(6))
        wrote(fc_pixel(buf + len, cap - len, (int16_t)x, (int16_t)y, color));
}

void game_line(int x0, int y0, int x1, int y1, uint8_t color)
{
    if (reserve(10))
        wrote(fc_line(buf + len, cap - len, (int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1,
                      color));
}

void game_rect(int x, int y, int w, int h, uint8_t color, bool filled)
{
    if (w <= 0 || h <= 0)
        return;
    if (reserve(11))
        wrote(fc_rect(buf + len, cap - len, (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                      color, filled));
}

void game_circle(int x, int y, int r, uint8_t color, bool filled)
{
    if (r < 0)
        return;
    if (reserve(9))
        wrote(fc_circle(buf + len, cap - len, (int16_t)x, (int16_t)y, (uint16_t)r, color, filled));
}

void game_poly(const int *xy, int n, uint8_t color, bool filled)
{
    if (xy == NULL || n < 1 || n > 65535)
        return;
    FcPoint *pts = malloc((size_t)n * sizeof *pts);
    if (pts == NULL) {
        fprintf(stderr, "game: no memory for a %d-point polygon\n", n);
        return;
    }
    for (int i = 0; i < n; i++)
        pts[i] = (FcPoint){ (int16_t)xy[2 * i], (int16_t)xy[2 * i + 1] };
    if (reserve(5 + 4 * (size_t)n))
        wrote(fc_polyline(buf + len, cap - len, pts, (uint16_t)n, color, filled));
    free(pts);
}

void game_text(int x, int y, int font, uint8_t fg, uint8_t bg, const char *s)
{
    if (s == NULL)
        return;
    size_t n = strlen(s);
    if (n > 65535)
        n = 65535;
    if (reserve(11 + n))
        wrote(fc_text(buf + len, cap - len, (int16_t)x, (int16_t)y, (uint16_t)font, fg, bg, s,
                      (uint16_t)n));
}

void game_image(int x, int y, int img)
{
    int slot = gimg_slot(img);
    if (slot < 0)
        return;
    if (reserve(7))
        wrote(fc_image(buf + len, cap - len, (int16_t)x, (int16_t)y, (uint16_t)slot));
}

void game_image_ex(int x, int y, int img, int sx, int sy, int sw, int sh, unsigned flags)
{
    int slot = gimg_slot(img);
    if (slot < 0)
        return;
    FcImageOptions opt = {
        .flip_h = flags & GAME_FLIP_H,
        .flip_v = flags & GAME_FLIP_V,
        .rotation = (FcRotation)(flags >> 2 & 3),
        .region = sw > 0 && sh > 0,
        .rx = (uint16_t)sx, .ry = (uint16_t)sy, .rw = (uint16_t)sw, .rh = (uint16_t)sh,
    };
    if (reserve(16))
        wrote(fc_image_advanced(buf + len, cap - len, (int16_t)x, (int16_t)y, (uint16_t)slot, &opt));
}

int game_scroll(int dx, int dy, uint8_t color)
{
    uint8_t *p = reserve(8);
    if (p == NULL)
        return -1;
    int n = fc_scroll(p, 8, (int16_t)dx, (int16_t)dy, color);
    if (n < 0) {
        errno = EINVAL;
        return -1;
    }
    wrote(n);
    return 0;
}
