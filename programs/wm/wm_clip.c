// The clipboard's store (wm.h, task 9.2.13): one reference-counted buffer
// (malloc, so PSRAM for its size), replaced whole by each set.
#include "wm.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static clip_buf *clip_now;   // NULL: empty

// Whether the n bytes at s are valid UTF-8 (strict: no overlong forms,
// surrogates or code points past U+10FFFF).
static bool utf8_valid(const uint8_t *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        uint8_t c = s[i];
        size_t len;
        uint32_t cp;
        if (c < 0x80) {
            i++;
            continue;
        } else if (c >= 0xC2 && c <= 0xDF) {
            len = 2;
            cp = c & 0x1F;
        } else if (c >= 0xE0 && c <= 0xEF) {
            len = 3;
            cp = c & 0x0F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            len = 4;
            cp = c & 0x07;
        } else {
            return false;
        }
        if (len > n - i)
            return false;
        for (size_t k = 1; k < len; k++) {
            if ((s[i + k] & 0xC0) != 0x80)
                return false;
            cp = cp << 6 | (s[i + k] & 0x3F);
        }
        if ((len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF
            || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += len;
    }
    return true;
}

int clip_set(unsigned type, const uint8_t *data, size_t len)
{
    if (len > WM_CLIP_MAX)
        return EFBIG;
    if (type != WM_CLIP_TEXT)
        return EINVAL;
    if (!utf8_valid(data, len))
        return EILSEQ;
    clip_buf *b = NULL;
    if (len > 0) {
        b = malloc(sizeof *b + len);
        if (b == NULL)
            return ENOMEM;
        b->refs = 1;
        b->type = (uint8_t)type;
        b->len = (uint32_t)len;
        memcpy(b->bytes, data, len);
    }
    clip_drop(clip_now);
    clip_now = b;
    return 0;
}

clip_buf *clip_take(void)
{
    if (clip_now != NULL)
        clip_now->refs++;
    return clip_now;
}

void clip_drop(clip_buf *b)
{
    if (b != NULL && --b->refs == 0)
        free(b);
}
