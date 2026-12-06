#include "kshell_format.h"

#include <stdio.h>

size_t kshell_hexdump_line(char *out, uint32_t addr, const uint8_t *bytes, size_t count)
{
    if (count > KSHELL_HEXDUMP_BYTES)
        count = KSHELL_HEXDUMP_BYTES;

    static const char hex[] = "0123456789ABCDEF";
    size_t n = (size_t)snprintf(out, KSHELL_HEXDUMP_LINE, "%08lX  ", (unsigned long)addr);

    for (size_t i = 0; i < KSHELL_HEXDUMP_BYTES; i++) {
        if (i == KSHELL_HEXDUMP_BYTES / 2)
            out[n++] = ' ';
        if (i < count) {
            out[n++] = hex[bytes[i] >> 4];
            out[n++] = hex[bytes[i] & 0xF];
        } else {
            out[n++] = ' ';
            out[n++] = ' ';
        }
        out[n++] = ' ';
    }

    out[n++] = ' ';
    out[n++] = '|';
    for (size_t i = 0; i < count; i++)
        out[n++] = (bytes[i] >= 0x20 && bytes[i] < 0x7F) ? (char)bytes[i] : '.';
    out[n++] = '|';
    out[n] = '\0';
    return n;
}

void kshell_format_size(char *out, uint64_t bytes)
{
    if (bytes != 0 && bytes % (1024 * 1024) == 0)
        snprintf(out, KSHELL_SIZE_TEXT, "%lluM", (unsigned long long)(bytes / (1024 * 1024)));
    else if (bytes != 0 && bytes % 1024 == 0)
        snprintf(out, KSHELL_SIZE_TEXT, "%lluK", (unsigned long long)(bytes / 1024));
    else
        snprintf(out, KSHELL_SIZE_TEXT, "%llu", (unsigned long long)bytes);
}
