// gemini: the response header "<2 digits><space><meta>", pure.
#pragma once
#include <stddef.h>

#define GEMINI_META_MAX 1024

// Parse line (without its CRLF): two digits 10-69, a space (it may be missing when meta is
// empty), meta up to 1024 bytes. 0 and *status, meta filled; -1 for anything else.
int gemini_header_parse(const char *line, size_t len, int *status, char *meta, size_t meta_size);

// A short name for a status ("Not found", "Success"...); an unknown one is named by its first digit.
const char *gemini_status_text(int status);

// The MIME type (lowercase; empty meta means text/gemini) and the charset ("utf-8" when
// the meta names none) of a 2x header's meta.
void gemini_mime(const char *meta, char *type, size_t type_size, char *charset, size_t charset_size);
