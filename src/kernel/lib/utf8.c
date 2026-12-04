#include "utf8.h"

#include <stdbool.h>

static bool is_continuation(unsigned char b)
{
    return (b & 0xc0) == 0x80;
}

// Bytes in the character a lead byte starts, or 0 if b never starts one.
// 0xc0 and 0xc1 could only start overlong forms; 0xf5 and up, code points
// above U+10FFFF.
static size_t char_length(unsigned char b)
{
    if (b < 0x80)
        return 1;
    if (b >= 0xc2 && b <= 0xdf)
        return 2;
    if (b >= 0xe0 && b <= 0xef)
        return 3;
    if (b >= 0xf0 && b <= 0xf4)
        return 4;
    return 0;
}

// Some lead bytes narrow what the second byte may be: E0 and F0 would
// otherwise allow overlong forms, ED surrogates, F4 code points above
// U+10FFFF.
static bool second_byte_ok(unsigned char lead, unsigned char b)
{
    switch (lead) {
    case 0xe0: return b >= 0xa0;
    case 0xed: return b <= 0x9f;
    case 0xf0: return b >= 0x90;
    case 0xf4: return b <= 0x8f;
    default:   return true;
    }
}

void utf8_reset(utf8_decoder_t *d)
{
    d->len = 0;
    d->need = 0;
}

size_t utf8_feed(utf8_decoder_t *d, char c)
{
    unsigned char b = (unsigned char)c;
    if (d->need > 0) {
        if (!is_continuation(b)) {
            utf8_reset(d);   // cut short: drop it, and b starts over below
        } else if (d->len == 1 && !second_byte_ok((unsigned char)d->buf[0], b)) {
            utf8_reset(d);
            return 0;
        } else {
            d->buf[d->len++] = c;
            if (d->len < d->need)
                return 0;
            d->need = 0;
            return d->len;
        }
    }

    size_t length = char_length(b);
    d->len = 0;
    if (length == 0)
        return 0;
    d->buf[d->len++] = c;
    if (length == 1)
        return 1;
    d->need = length;
    return 0;
}

size_t utf8_last_start(const char *text, size_t len)
{
    while (len > 0 && is_continuation((unsigned char)text[len - 1]))
        len--;
    return len > 0 ? len - 1 : 0;
}
