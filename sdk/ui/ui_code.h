// ui_code.h: the code editor widget (9.2.19). The widget itself comes with
// 9.2.19a2; for now this header holds only the position type that the
// private text buffer (code/code_buf.h) and the widget share.
#ifndef UI_CODE_H
#define UI_CODE_H

// A place in the text: 0-based line, and column in bytes (always at the start
// of a UTF-8 sequence once clamped by the buffer).
typedef struct {
    int line, col;
} ui_code_pos;

#endif
