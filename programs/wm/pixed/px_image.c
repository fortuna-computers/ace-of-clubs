#include "px_image.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int px_image_init(px_image *im, int w, int h, int color)
{
    if (w < 1 || w > PX_MAX_W || h < 1 || h > PX_MAX_H || color < 0 || color > 15) {
        errno = EINVAL;
        return -1;
    }
    uint8_t *pix = malloc((size_t)w * h);
    if (!pix) {
        errno = ENOMEM;
        return -1;
    }
    memset(pix, color, (size_t)w * h);
    im->w = w;
    im->h = h;
    im->transparent = PX_NO_TRANSPARENT;
    im->pix = pix;
    return 0;
}

void px_image_free(px_image *im)
{
    free(im->pix);
    im->pix = NULL;
    im->w = im->h = 0;
}

int px_get(const px_image *im, int x, int y)
{
    if (x < 0 || y < 0 || x >= im->w || y >= im->h)
        return -1;
    return im->pix[(size_t)y * im->w + x];
}

void px_set(px_image *im, int x, int y, int color)
{
    if (x < 0 || y < 0 || x >= im->w || y >= im->h)
        return;
    im->pix[(size_t)y * im->w + x] = (uint8_t)(color & 0x0F);
}
