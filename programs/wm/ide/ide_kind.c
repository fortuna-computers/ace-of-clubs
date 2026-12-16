// ide_kind.c -- file kind detection. See ide_kind.h.
#include "ide_kind.h"

#include <string.h>
#include <strings.h>

// 1 when the bytes are text. An incomplete sequence at the very end is accepted.
static int head_is_text(const unsigned char *b, size_t n)
{
    for (size_t i = 0; i < n; ) {
        unsigned char c = b[i];
        if (c == 0) return 0;
        if (c < 0x80) { i++; continue; }
        size_t len = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xC2 && c <= 0xDF ? 2 : 0;
        if (!len) return 0;
        for (size_t k = 1; k < len; k++) {
            if (i + k >= n) return 1;                       // cut by the end of the head
            if ((b[i + k] & 0xC0) != 0x80) return 0;
            if (k == 1) {                                   // overlongs, surrogates, > U+10FFFF
                unsigned char d = b[i + 1];
                if ((c == 0xE0 && d < 0xA0) || (c == 0xED && d > 0x9F) ||
                    (c == 0xF0 && d < 0x90) || (c == 0xF4 && d > 0x8F))
                    return 0;
            }
        }
        i += len;
    }
    return 1;
}

ide_kind ide_file_kind(const char *name, const void *head, size_t n)
{
    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    const char *ext = strrchr(base, '.');
    ide_kind k = IDE_KIND_TEXT;
    if (ext) {
        if (!strcasecmp(ext, ".lua")) k = IDE_KIND_LUA;
        else if (!strcasecmp(ext, ".tl")) k = IDE_KIND_TEAL;
        else if (!strcasecmp(ext, ".c") || !strcasecmp(ext, ".h")) k = IDE_KIND_C;
        else if (!strcasecmp(ext, ".md") || !strcasecmp(ext, ".markdown")) k = IDE_KIND_MARKDOWN;
    }
    if (n > IDE_KIND_HEAD) n = IDE_KIND_HEAD;
    return head_is_text(head, n) ? k : IDE_KIND_BINARY;
}
