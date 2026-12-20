// ui_art.c: card slots for the art sheet's images (task 9.15b). A slot is taken and the image
// uploaded the first time a widget draws it, one per (image, ink color); the card forgetting its
// images (WM_EV_LOST) only marks them for upload again, the slots stay ours.
#include "ui_internal.h"

#include <errno.h>

#define MAX_SLOTS 16   // check mark and radio dot in each theme color, and the message box icons

static struct {
    const art_image *img;
    uint8_t ink;
    int slot;       // the card slot, -1 before the first upload
    bool uploaded;
} cache[MAX_SLOTS];
static int cached;

int ui__art_slot(const art_image *img, int ink)
{
    int i;
    for (i = 0; i < cached; i++)
        if (cache[i].img == img && cache[i].ink == ink)
            break;
    if (i == cached) {
        if (cached == MAX_SLOTS)
            return ui__fail("ui__art_slot", ENOSPC, "more than %d images in use", MAX_SLOTS);
        cache[i] = (typeof(cache[0])){ img, (uint8_t)ink, -1, false };
        cached++;
    }
    if (cache[i].uploaded)
        return cache[i].slot;
    uint8_t fvb[9 + 16 * 32];   // the biggest image is 32x32 at 4 bits per pixel
    if (art_fvb_size(img) > sizeof fvb)
        return ui__fail("ui__art_slot", EINVAL, "image %dx%d is too big", img->w, img->h);
    int n = art_fvb(img, (uint8_t)ink, fvb, sizeof fvb);
    if (n < 0)
        return ui__fail("ui__art_slot", errno, "image %dx%d, ink %d", img->w, img->h, ink);
    if (cache[i].slot < 0)
        cache[i].slot = uib_image_alloc();
    if (cache[i].slot < 0 || uib_upload(cache[i].slot, fvb, (size_t)n) < 0)
        return ui__fail("ui__art_slot", errno, "upload of image %dx%d", img->w, img->h);
    cache[i].uploaded = true;
    return cache[i].slot;
}

void ui__art_lost(void)
{
    for (int i = 0; i < cached; i++)
        cache[i].uploaded = false;
}

int ui__draw_art(ui_widget *w, int x, int y, const art_image *img, int ink)
{
    int slot = ui__art_slot(img, ink);
    return slot < 0 ? -1 : ui_draw_image(w, x, y, slot);
}

// The program is over with the widget library (ui_shutdown): the slots go with the connection.
void ui__art_reset(void)
{
    cached = 0;
}
