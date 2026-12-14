// px_palette: the 16 fixed colors of the card as swatches (two columns of
// eight), and the primary/secondary pair beside them.
#ifndef PX_PALETTE_H
#define PX_PALETTE_H

#include "pixed.h"
#include "ui.h"

#define PX_PAL_WIDTH 100
#define PX_PAL_HEIGHT 112

// A click sets doc->primary (left) or doc->secondary (right), then calls
// changed(user). The widget repaints itself; px_palette_refresh after the
// program changes a color or the transparent index.
ui_widget *px_palette_new(ui_widget *parent, int x, int y, px_doc *doc,
                          void (*changed)(void *user), void *user);
void px_palette_refresh(ui_widget *w);

#endif
