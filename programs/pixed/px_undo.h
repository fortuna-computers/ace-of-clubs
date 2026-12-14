// px_undo: undo and redo by inverse steps. A step keeps only what reverses
// it: the old pixels of the changed rectangle (packed 4 bpp), the flip
// direction, the old transparent index, or the old size (and the old image,
// when the canvas shrank). At most PX_UNDO_STEPS steps and PX_UNDO_BYTES
// bytes of saved pixels; the oldest go first, the newest always stays.
#ifndef PX_UNDO_H
#define PX_UNDO_H

#include "px_image.h"

#define PX_UNDO_STEPS 100
#define PX_UNDO_BYTES (1 << 20)

typedef struct px_undo px_undo;

px_undo *px_undo_new(void);
void px_undo_free(px_undo *u);
void px_undo_clear(px_undo *u);

// Each of these, called when an edit is done, records its inverse and drops
// the redo steps. 0, or -1 with errno ENOMEM (nothing recorded).

// Pixels of r (clipped to `old`) as they are in `old`, the image before the
// edit. An empty area records nothing.
int px_undo_pixels(px_undo *u, const px_image *old, px_rect r);
int px_undo_flip(px_undo *u, bool horizontal);
int px_undo_transparent(px_undo *u, uint8_t old_index);
// `before` is the image as it was; new_w x new_h the size it was changed to,
// color the fill of the new area (needed to redo a grow).
int px_undo_canvas(px_undo *u, const px_image *before, int new_w, int new_h, int color);

// Apply the newest step's inverse and move it to the redo list (and back).
// Returns the changed area (the whole image for a flip, transparency or
// canvas step); w == 0 and nothing done when there is no step.
px_rect px_undo_undo(px_undo *u, px_image *im);
px_rect px_undo_redo(px_undo *u, px_image *im);
bool px_undo_can_undo(const px_undo *u);
bool px_undo_can_redo(const px_undo *u);

#endif
