// iv_core.h: the Image Viewer's pure helpers (no window, no files): which names it opens, which picture
// comes next in a folder, where a picture sits in the window. Host-tested.
#ifndef IV_CORE_H
#define IV_CORE_H

#include <stdbool.h>

// A name this viewer opens, by extension (case-insensitive): png jpg jpeg gif bmp fvb, and names ending in .fvb.gz.
bool iv_is_image(const char *name);
// FVB (.fvb or .fvb.gz): the files "Edit in Pixel Editor" is offered for.
bool iv_is_fvb(const char *name);
// The picture after (dir = +1) or before (dir = -1) `cur` among names[0..n), which is the
// folder's listing in any order. Only iv_is_image names count, ordered by strcasecmp. Wraps
// around. If `cur` is not in the list, takes the first name after (or before) where it would be.
// NULL when no image is in the list.
const char *iv_neighbor(const char *const *names, int n, const char *cur, int dir);
// Where a w x h picture sits in a box_w x box_h client area: centered, x/y >= 0.
void iv_center(int w, int h, int box_w, int box_h, int *x, int *y);

#endif
