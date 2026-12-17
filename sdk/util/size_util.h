// size_util: size strings the programs share (14.25a).
#ifndef SIZE_UTIL_H
#define SIZE_UTIL_H

#include <stdint.h>

// Parse a size: decimal digits with an optional K or M suffix (either case, 1024-based), no
// spaces and no other suffix ("64K", "1M", "65536"). Returns 0 and sets *out, or -1 with errno
// EINVAL for a bad syntax or a value that does not fit 32 bits.
int size_parse(const char *s, uint32_t *out);

#endif
