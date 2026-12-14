// Hex editor's pure parts: parsing what the user types, searching, texts.
// Host-tested (test/test_hexedit.c); no widgets here.
#ifndef HX_CORE_H
#define HX_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HX_MAX 1048576      // the biggest file the editor opens (1 MB)

// "text" in double quotes -> its bytes (no escapes); else hex digit pairs,
// blanks between bytes allowed. 0 with *n the byte count, or -1 (empty, odd
// digits, bad character, missing closing quote, more than size bytes).
int hx_parse_find(const char *in, uint8_t *out, size_t size, size_t *n);

// A hex offset, optional 0x/0X, blanks around allowed. 0 or -1.
int hx_parse_offset(const char *in, size_t *off);

// First match of pat at >= from, else wrapping to [0, from). -1: none.
long hx_find(const uint8_t *hay, size_t n, const uint8_t *pat, size_t m, size_t from);

// "Offset 0x1F0 (496) | 0x7F 127 | Sel 12 | OVR | 4096 bytes".
void hx_status(char *out, size_t size, const uint8_t *data, size_t n,
               size_t cursor, size_t sel_len, bool insert);

// "*name - Hex Editor" ("Untitled" for an empty path).
void hx_title(char *out, size_t size, const char *path, bool modified);

#endif
