// gopherwin: a Gopher page as Markdown for the Markdown view (sdk/ui/ui_view.h).
// Pure. Columns survive because runs of spaces become U+00A0.
#pragma once
#include <stddef.h>

#include "gopher_menu.h"

// raw as UTF-8: a malloc'd copy with every byte >= 0x80 read as Latin-1 when
// raw is not valid UTF-8 (*out_len set); NULL and errno 0 when raw is valid
// UTF-8 already (use raw as is); NULL and ENOMEM.
char *gmd_utf8(const char *raw, size_t len, size_t *out_len);

// A parsed menu (GOPHER_PARSE_MENU) / text (GOPHER_PARSE_TEXT) as Markdown:
// malloc'd, NUL-terminated, *len set. NULL and ENOMEM.
char *gmd_menu(const gopher_page_t *p, size_t *len);
char *gmd_text(const gopher_page_t *p, size_t *len);

// A page that is one picture: "![NAME](<URL>)", NAME escaped like page text.
// malloc'd, NUL-terminated, *len set. NULL and ENOMEM.
char *gmd_image(const char *name, const char *url, size_t *len);
