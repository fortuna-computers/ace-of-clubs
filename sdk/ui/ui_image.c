// Image (task 9.2.10): shows a card image slot the program uploaded itself
// (wm_image_alloc, wm_upload), centered, with an optional sunken frame. The
// widget never uploads, frees or checks the slot. No mouse or keys.
#include "ui_internal.h"

#include <errno.h>

#define SLOT_MAX 1023

typedef struct {
    int slot;           // -1: empty
    int img_w, img_h;
    bool frame;
} image;

static int image_proc(ui_widget *w, int msg, void *arg)
{
    image *im = ui_widget_data(w);
    if (msg != UI_MSG_PAINT)
        return ui_default_proc(w, msg, arg);
    // Transparent: the parent's face shows through.
    int inner = im->frame ? 2 : 0;
    if (im->frame)
        ui_draw_bevel(w, 0, 0, w->w, w->h, true);
    if (im->slot >= 0) {
        int iw = w->w - 2 * inner, ih = w->h - 2 * inner;
        if (im->frame)
            ui_draw_clip(w, inner, inner, iw, ih);   // too big an image stays off the frame
        ui_draw_image(w, inner + (iw - im->img_w) / 2, inner + (ih - im->img_h) / 2, im->slot);
    }
    return 1;
}

static bool is_image(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return false;
    if (w->proc != image_proc) {
        ui__fail(fn, EINVAL, "not an image");
        return false;
    }
    return true;
}

static int check_args(const char *fn, int slot, int img_w, int img_h)
{
    if (slot < -1 || slot > SLOT_MAX)
        return ui__fail(fn, EINVAL, "slot %d: not -1 or 0-%d", slot, SLOT_MAX);
    if (img_w < 0 || img_h < 0)
        return ui__fail(fn, EINVAL, "image size %dx%d", img_w, img_h);
    return 0;
}

ui_widget *ui_image_new(ui_widget *parent, int x, int y, int w, int h, int slot, int img_w,
                        int img_h)
{
    if (w <= 0 || h <= 0) {
        ui__fail("ui_image_new", EINVAL, "size %dx%d: both are required", w, h);
        return NULL;
    }
    if (check_args("ui_image_new", slot, img_w, img_h) < 0)
        return NULL;
    ui_widget *n = ui_widget_new(parent, image_proc, x, y, w, h, sizeof(image));
    if (n == NULL)
        return NULL;
    *(image *)n->data = (image){ slot, img_w, img_h, false };
    return n;
}

int ui_image_set(ui_widget *w, int slot, int img_w, int img_h)
{
    if (!is_image(w, "ui_image_set") || check_args("ui_image_set", slot, img_w, img_h) < 0)
        return -1;
    image *im = ui_widget_data(w);
    im->slot = slot;
    im->img_w = img_w;
    im->img_h = img_h;
    ui__invalidate_behind(w);   // transparent: the old image sits on the parent's paint
    return 0;
}

int ui_image_set_frame(ui_widget *w, bool on)
{
    if (!is_image(w, "ui_image_set_frame"))
        return -1;
    ((image *)w->data)->frame = on;
    ui__invalidate_behind(w);
    return 0;
}
