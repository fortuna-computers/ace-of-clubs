// Hex dump formatting for kshell: plain C, no ESP-IDF, host-tested.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define KSHELL_HEXDUMP_BYTES 16   // bytes per line
#define KSHELL_HEXDUMP_LINE  80   // buffer size that fits any line

// Format one line: address, up to 16 bytes in hex, then the bytes as text
// ('.' for non-printable). A short line is padded so the text column lines
// up. Writes a NUL-terminated line, without '\n', into out
// (KSHELL_HEXDUMP_LINE bytes). Returns its length.
//   3FC88000  48 65 6C 6C 6F 00 00 00  00 00 00 00 00 00 00 00  |Hello...........|
size_t kshell_hexdump_line(char *out, uint32_t addr, const uint8_t *bytes, size_t count);
