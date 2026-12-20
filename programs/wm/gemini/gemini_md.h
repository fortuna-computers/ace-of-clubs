// gemini: Gemini pages as Markdown for the Markdown view (sdk/ui/ui_view.h). Pure.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "gemini_url.h"

// A text/gemini body as Markdown: malloc'd, NUL-terminated, *md_len set. Links are resolved
// against base (a link to another scheme gets " (SCHEME)" after its text). A body that is not
// valid UTF-8 is read as Latin-1. NULL and ENOMEM.
char *gmd_page(const char *body, size_t len, const gemini_url_t *base, size_t *md_len);

// Any other text/* body as one code block (same UTF-8 rule).
char *gmd_plain(const char *body, size_t len, size_t *md_len);

// An error page for a non-2x status: a heading with the status and its text, the server's meta
// and the URL. Status 6x adds that client certificates are not supported.
char *gmd_error(int status, const char *meta, const char *url, size_t *md_len);

// A page of our own: a heading, a paragraph and the URL.
char *gmd_notice(const char *title, const char *text, const char *url, size_t *md_len);

// A page of one picture (an image/* answer): `![NAME](<URL>)`; the view asks for the picture
// by its URL (UI_IMAGE) and the program answers from the bytes it holds.
char *gmd_image(const char *name, const char *url, size_t *md_len);

// The text of the first heading (`#` to `###`, outside a code block) of Markdown made by gmd_page,
// its backslash escapes undone, in out (cut to size, at a byte). false (out empty) without one.
bool gmd_title(const char *md, size_t md_len, char *out, size_t size);
