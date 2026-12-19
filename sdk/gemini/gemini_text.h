// gemini: the line classifier of text/gemini, pure, no allocation.
#pragma once
#include <stddef.h>

typedef enum {
    GT_TEXT, GT_LINK, GT_H1, GT_H2, GT_H3, GT_ITEM, GT_QUOTE,
    GT_PRE_START,   // the opening fence; text is the alt text
    GT_PRE,         // a line inside a preformatted block, as it is
    GT_PRE_END,
} gt_kind;

typedef struct {
    gt_kind kind;
    const char *text;   // into the body, not NUL-terminated
    size_t text_len;
    const char *url;    // GT_LINK only
    size_t url_len;
} gt_line;

typedef struct {
    int pre;            // inside a preformatted block
} gt_state;

// Classify the next line of [*p, end) (CRLF or LF ends it; a last line may have none) and
// advance *p. Returns 1 with *out filled, 0 at the end. A GT_LINK with no description has
// text_len 0 (show the URL). An unclosed block ends with the body.
int gemini_text_next(gt_state *st, const char **p, const char *end, gt_line *out);
