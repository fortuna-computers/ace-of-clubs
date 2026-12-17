#include "wm_dialog_size.h"
#include <stdbool.h>

void wm_dialog_size(const wm_dialog_in *in, wm_dialog_out *out)
{
    int pad = in->pad;
    int text_h = in->lines * in->row_h;
    bool image = in->image_w > 0 && in->image_h > 0;
    int content_h = image && in->image_h > text_h ? in->image_h : text_h;

    out->text_x = image ? pad + in->image_w + pad : pad;
    out->text_y = pad + (content_h - text_h) / 2;   // centered against a taller image
    out->w = out->text_x + in->chars * in->font_w + pad;
    if (out->w < in->title_w)
        out->w = in->title_w;
    out->h = pad + content_h + pad;
    if (in->buttons_h > 0) {
        if (out->w < in->buttons_w)
            out->w = in->buttons_w;
        out->h += in->buttons_h;
    }
}
