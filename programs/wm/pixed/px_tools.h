// px_tools: drawing tools. All clip to the image and return the bounds of
// what they drew (empty: w == 0), even when no color changed.
#ifndef PX_TOOLS_H
#define PX_TOOLS_H

#include "px_image.h"

px_rect px_line(px_image *im, int x0, int y0, int x1, int y1, int color);   // both ends included
px_rect px_rectangle(px_image *im, int x0, int y0, int x1, int y1, int color, bool fill);  // corners in any order
px_rect px_fill(px_image *im, int x, int y, int color);   // 4-connected; same color or outside: empty
void    px_flip(px_image *im, bool horizontal);
// Resize from the top-left; new area gets `color`. 0, or -1 (EINVAL, ENOMEM) with im untouched.
int     px_canvas_size(px_image *im, int w, int h, int color);

#endif
