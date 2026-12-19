// Host unit tests for the gpu.clock_khz parser (gfx_clock.c).
#include <assert.h>
#include <stdio.h>

#include "gfx_clock.h"

static void good(const char *s, uint32_t want)
{
    uint32_t k = 0;
    assert(gfx_parse_clock_khz(s, &k));
    assert(k == want);
}

static void bad(const char *s)
{
    uint32_t k = 7;
    assert(!gfx_parse_clock_khz(s, &k));
    assert(k == 7);   // untouched
}

int main(void)
{
    good("8000", 8000);
    good("100", 100);
    good("80000", 80000);
    good("1200", 1200);
    bad("");
    bad(NULL);
    bad("abc");
    bad("99");
    bad("80001");
    bad("8000x");
    bad("-5");
    bad(" 8000");
    bad("99999999999999999999");
    printf("test_gfx_clock: ok\n");
    return 0;
}
