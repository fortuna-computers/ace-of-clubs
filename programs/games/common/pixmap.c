#include "pixmap.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <game.h>

#define FVB_HEADER 9

// The palette index of a sprite character, or -1 for '.', -2 for a bad one.
static int color_of(char c)
{
    if (c == '.')
        return -1;
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -2;
}

uint8_t *pixmap_fvb(const char *const *rows, int h, size_t *n)
{
    if (h <= 0 || rows == NULL || rows[0] == NULL) {
        fprintf(stderr, "pixmap: no rows\n");
        errno = EINVAL;
        return NULL;
    }
    size_t w = strlen(rows[0]);
    if (w == 0 || w > 0xFFFF || h > 0xFFFF) {
        fprintf(stderr, "pixmap: row 0: width %zu, height %d\n", w, h);
        errno = EINVAL;
        return NULL;
    }
    unsigned used = 0;      // bit c: color c appears
    bool transparent = false;
    for (int r = 0; r < h; r++) {
        if (strlen(rows[r]) != w) {
            fprintf(stderr, "pixmap: row %d: %zu chars, expected %zu\n", r, strlen(rows[r]), w);
            errno = EINVAL;
            return NULL;
        }
        for (size_t x = 0; x < w; x++) {
            int c = color_of(rows[r][x]);
            if (c == -2) {
                fprintf(stderr, "pixmap: row %d: bad char '%c' at column %zu\n", r, rows[r][x], x);
                errno = EINVAL;
                return NULL;
            }
            if (c < 0)
                transparent = true;
            else
                used |= 1u << c;
        }
    }
    int tindex = 255;       // no '.': an index no pixel has
    if (transparent) {
        for (int c = 0; c < 16; c++) {
            if (!(used & 1u << c)) {
                tindex = c;
                break;
            }
        }
        if (tindex == 255) {
            fprintf(stderr, "pixmap: all 16 colors used and a '.': no transparent index\n");
            errno = EINVAL;
            return NULL;
        }
    }
    size_t stride = (w + 1) / 2;
    uint8_t *p = calloc(1, FVB_HEADER + stride * (size_t)h);
    if (p == NULL)
        return NULL;
    p[0] = 'F';
    p[1] = 'B';
    p[2] = 1;
    p[3] = (uint8_t)(w & 0xFF);
    p[4] = (uint8_t)(w >> 8);
    p[5] = (uint8_t)(h & 0xFF);
    p[6] = (uint8_t)(h >> 8);
    p[7] = (uint8_t)tindex;
    p[8] = 0;
    for (int r = 0; r < h; r++) {
        for (size_t x = 0; x < w; x++) {
            int c = color_of(rows[r][x]);
            uint8_t v = (uint8_t)(c < 0 ? tindex : c);
            uint8_t *b = &p[FVB_HEADER + (size_t)r * stride + x / 2];
            *b = (uint8_t)(x % 2 == 0 ? (*b & 0x0F) | v << 4 : (*b & 0xF0) | v);
        }
    }
    // An odd width leaves a zero padding nibble at the end of each row.
    *n = FVB_HEADER + stride * (size_t)h;
    return p;
}

int pixmap_load(const char *const *rows, int h)
{
    size_t n;
    uint8_t *p = pixmap_fvb(rows, h, &n);
    if (p == NULL)
        return -1;
    int img = game_image_upload(p, n);
    int err = errno;
    free(p);
    errno = err;
    return img;
}
