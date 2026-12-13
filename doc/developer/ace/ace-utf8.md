# ace/utf8.h

UTF-8 helpers for line editors: turn typed bytes into whole, valid characters, and find where a line's last character starts (for Backspace). The kernel's own, shared with programs. There is no Lua binding.

## Functions

- [`ace_utf8_reset`](#ace_utf8_reset)
- [`ace_utf8_feed`](#ace_utf8_feed)
- [`ace_utf8_last_start`](#ace_utf8_last_start)

## ace_utf8_reset

### Synopsis

```c fragment
#define ACE_UTF8_MAX 4   // bytes in the longest character

typedef struct {
    char buf[ACE_UTF8_MAX];  // the character so far
    size_t len;              // bytes in buf
    size_t need;             // bytes the character takes; 0 between characters
} ace_utf8_decoder_t;

void ace_utf8_reset(ace_utf8_decoder_t *d);
```

### Description

Starts a decoder with no character under way.

## ace_utf8_feed

### Synopsis

```c fragment
size_t ace_utf8_feed(ace_utf8_decoder_t *d, char c);
```

### Description

Adds one byte.

### Return value

The length of the character now finished in `d->buf` (1 for ASCII), or 0 while one is still under way or when bytes were dropped.

### Notes

Malformed input is dropped: stray continuation bytes, bytes that never start a character, overlong forms, surrogates, code points above U+10FFFF. A character cut short by a byte that does not continue it is dropped, and that byte starts over.

## ace_utf8_last_start

### Synopsis

```c fragment
size_t ace_utf8_last_start(const char *text, size_t len);
```

### Description

Finds where the last character of `text[0..len)` starts; `text` is assumed valid UTF-8.

### Return value

The offset; 0 for empty text.
