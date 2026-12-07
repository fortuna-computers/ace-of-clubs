// gopher: what the server sent, as lines of a menu or of a text; the item
// types; display helpers (clip, wrap, find). Pure.
#pragma once
#include <stddef.h>

#include "gopher_url.h"

typedef enum {
    GOPHER_PARSE_MENU,    // menu lines: type, display, selector, host, port
    GOPHER_PARSE_TEXT,    // text for the screen: tabs expanded to 8 columns
    GOPHER_PARSE_PLAIN,   // text for stdout: tabs kept
} gopher_parse_t;

typedef enum {
    GOPHER_ACT_NONE,      // shown only (info, error)
    GOPHER_ACT_MENU,
    GOPHER_ACT_TEXT,
    GOPHER_ACT_SEARCH,
    GOPHER_ACT_BINARY,    // saved to a file
    GOPHER_ACT_WWW,       // only the URL is shown
    GOPHER_ACT_TELNET,
    GOPHER_ACT_CSO,       // unsupported
    GOPHER_ACT_UNKNOWN,
} gopher_action_t;

// One line. The strings live in the page's buf, at these offsets.
typedef struct {
    char type;            // item type; 'i' for text lines and sloppy menu lines
    size_t text, selector, host;
    int port;
} gopher_line_t;

typedef struct {
    gopher_line_t *lines;
    int n;
    char *buf;
    size_t size;          // bytes of buf in use
    int truncated;        // the server's answer was cut at the cap
} gopher_page_t;

// Parse len bytes of an answer (raw is not kept). NULL on out of memory.
gopher_page_t *gopher_page_parse(gopher_parse_t how, const char *raw, size_t len, int truncated);
void gopher_page_free(gopher_page_t *p);
size_t gopher_page_bytes(const gopher_page_t *p);   // memory held, for the history's cap

static inline const char *gopher_text(const gopher_page_t *p, int i) { return p->buf + p->lines[i].text; }

// The action for an item type, and its label ("[DIR]"; "[ x ]" for an
// unknown type x) in out (at least 8 bytes).
gopher_action_t gopher_type_action(char type);
void gopher_type_label(char type, char *out);

// Can the cursor stop on line i, and open it?
int gopher_selectable(const gopher_page_t *p, int i);
// The URL line i points to.
void gopher_line_url(const gopher_page_t *p, int i, gopher_url_t *u);
// Line i of a menu as the batch mode prints it: LABEL DISPLAY, and for a
// selectable item a tab and its URL. No line end.
void gopher_menu_line(const gopher_page_t *p, int i, char *buf, size_t size);

// Display helpers; a character is one UTF-8 sequence, one column.
size_t gopher_chars(const char *s);                          // characters in s
size_t gopher_clip(const char *s, int cols);                 // bytes of the longest prefix of at most cols characters
const char *gopher_tail(const char *s, int cols);            // start of the longest suffix of at most cols characters
// The row of a wrapped line that starts at byte off ends before the returned
// offset; it is the last row when the result reaches strlen(line).
size_t gopher_wrap_next(const char *line, size_t off, int cols);
// Case-insensitive (ASCII) substring test.
int gopher_find(const char *text, const char *needle);
