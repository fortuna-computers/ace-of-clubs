// px_text: the editor's small text and zoom helpers.
#ifndef PX_TEXT_H
#define PX_TEXT_H

#include <stdbool.h>
#include <stddef.h>

// "32x32", " 32 X 32 ": 1..640 by 1..480. 0, or -1.
int  px_parse_size(const char *s, int *w, int *h);
// Largest of 1, 2, 4, 8, 16 at which the image fits the view; 1 if none.
int  px_fit_zoom(int img_w, int img_h, int view_w, int view_h);
// "12, 7 | color 9 | 32x32 | 8x"; with x < 0 (pointer outside): "  | 32x32 | 8x".
void px_status(char *out, size_t size, int x, int y, int color, int w, int h, int zoom);
// "[*]name - Pixel Editor"; a NULL or empty path is "Untitled".
void px_title(char *out, size_t size, const char *path, bool modified);

#endif
