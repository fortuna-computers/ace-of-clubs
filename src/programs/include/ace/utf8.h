// Ace of Clubs: UTF-8 helpers for line editors: turn typed bytes into
// whole, valid characters, and find where a line's last character starts
// (for Backspace). The kernel's own, shared with programs.
#pragma once

#include <stddef.h>

#define ACE_UTF8_MAX 4   // bytes in the longest character

// Builds one character from bytes typed one at a time.
typedef struct {
    char buf[ACE_UTF8_MAX];   // the character so far
    size_t len;               // bytes in buf
    size_t need;              // bytes the character takes; 0 between characters
} ace_utf8_decoder_t;

// Start with no character under way.
void ace_utf8_reset(ace_utf8_decoder_t *d);

// Add one byte. Returns the length of the character now finished in d->buf
// (1 for ASCII), or 0 while one is still under way or when bytes were
// dropped. Malformed input is dropped: stray continuation bytes, bytes that
// never start a character, overlong forms, surrogates, code points above
// U+10FFFF. A character cut short by a byte that does not continue it is
// dropped, and that byte starts over.
size_t ace_utf8_feed(ace_utf8_decoder_t *d, char c);

// Where the last character of text[0..len) starts; 0 for empty text.
// text is assumed valid UTF-8.
size_t ace_utf8_last_start(const char *text, size_t len);
