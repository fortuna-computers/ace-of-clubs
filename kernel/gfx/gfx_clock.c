#include "gfx_clock.h"

#include <stddef.h>

#define CLOCK_MIN_KHZ 100
#define CLOCK_MAX_KHZ 80000

bool gfx_parse_clock_khz(const char *text, uint32_t *khz)
{
    if (text == NULL || *text == '\0')
        return false;
    uint32_t v = 0;
    for (const char *p = text; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return false;
        v = v * 10 + (uint32_t)(*p - '0');
        if (v > CLOCK_MAX_KHZ)
            return false;
    }
    if (v < CLOCK_MIN_KHZ)
        return false;
    *khz = v;
    return true;
}
