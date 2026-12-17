// The size of a WM dialog's client part (wm_dialog.c; task 9.19), apart from
// the window code so the host tests can check it.
#pragma once

typedef struct {
    int font_w, row_h;      // the theme font's cell width, one text row's height
    int chars;              // the longest text line, in characters
    int title_w;            // the width the title needs, in pixels
    int lines;              // the number of text lines
    int buttons_w;          // the width the buttons need (0: no buttons)
    int buttons_h;          // the height they add below the text (0: no buttons)
    int image_w, image_h;   // the picture left of the text (0: none)
    int pad;                // the gap around everything
} wm_dialog_in;

typedef struct {
    int w, h;               // the client part
    int text_x, text_y;     // the text's top left corner; the image is at (pad, pad)
} wm_dialog_out;

void wm_dialog_size(const wm_dialog_in *in, wm_dialog_out *out);
