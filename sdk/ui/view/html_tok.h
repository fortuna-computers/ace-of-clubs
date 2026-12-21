// A streaming, forgiving HTML tokenizer (task 14.3d), private to the Markdown
// view: view_html.c (17.3d) turns its tokens into the document model.
//
// Feed it the page in any number of pieces; the tokens are the same however
// the input is split. Bytes are decoded from the page's charset to UTF-8 first,
// so text and attribute values come out as UTF-8 with entities decoded.
// Tokens: start tag (lower-case name, attributes, self-closing flag), end tag,
// text. Comments, doctypes and `<?...>` are dropped. The contents of `script`
// and `style` are skipped up to their end tag; `textarea` and `title` are raw
// text (entities decoded, no tags). Forgiving: a `<` not followed by a name is
// text, attribute values may be unquoted, an attribute may have no value, a
// missing `>` at the end of the input ends the tag.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { UI__HTML_UTF8, UI__HTML_LATIN1, UI__HTML_CP1252 };

// The charset named by a label ("utf-8", "ISO-8859-1", "windows-1252", ...,
// case-insensitive), or -1 for one we cannot decode.
int ui__html_charset_by_name(const char *name);

enum { UI__HTML_START, UI__HTML_END, UI__HTML_TEXT };

typedef struct { const char *name; const char *value; } ui__html_attr;

// All pointers are valid only during the callback. `attrs` is empty for an end
// tag. A repeated attribute keeps its first value; at most 32 are kept.
typedef struct {
    int kind;
    const char *name;               // START, END: lower-case, NUL-terminated
    const ui__html_attr *attrs;     // START
    int nattrs;
    bool self_closing;              // START: written `<x/>`
    const char *text;               // TEXT: UTF-8, NUL-terminated, never empty
    size_t len;
} ui__html_token;

// Return 0 to go on; any other value stops the feed and is returned by it.
typedef int (*ui__html_cb)(void *ctx, const ui__html_token *tok);

enum { UI__HTML_MAX_ATTRS = 32 };

typedef struct {
    ui__html_cb cb;
    void *ctx;
    int charset;
    int state;
    // charset decoder (UTF-8 sequence in progress)
    uint32_t cp, mincp;
    int need;
    // text (and raw text) being collected, raw bytes, entities not decoded yet
    char *text;
    size_t text_len, text_cap;
    // the tag being collected
    char *tag;
    size_t tag_len, tag_cap;
    bool tag_end;
    char quote, last;
    char raw[12];                   // name of the raw-text element we are in
    int dashes, bang;
    ui__html_attr attrs[UI__HTML_MAX_ATTRS];
} ui__html_tok;

void ui__html_tok_init(ui__html_tok *t, int charset, ui__html_cb cb, void *ctx);
// 0, -ENOMEM, or what the callback returned.
int ui__html_tok_feed(ui__html_tok *t, const char *data, size_t len);
// The input is over: finishes the open tag or text. The tokenizer can be fed again after.
int ui__html_tok_end(ui__html_tok *t);
void ui__html_tok_free(ui__html_tok *t);

// Decodes the character references in s[0..len) in place (the result is never
// longer); returns the new length, does not NUL-terminate. Unknown names and a
// `&` that starts no reference stay as written. The legacy names (Latin-1, amp lt gt
// quot, AMP LT GT QUOT COPY REG) also decode without ';'; with in_attr (an attribute
// value) not when a letter, digit or '=' follows, so "?a=1&copy=2" survives.
size_t ui__html_decode_entities(char *s, size_t len, bool in_attr);
