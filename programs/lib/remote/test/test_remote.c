// Host test for telnetd_addr.c.
#include <stdio.h>

#include "telnetd_addr.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define IP(a, b, c, d) ((uint32_t)(a) << 24 | (b) << 16 | (c) << 8 | (d))

int main(void)
{
    // inside, at both edges of each private range
    CHECK(telnetd_allowed(IP(127, 0, 0, 1), 0));
    CHECK(telnetd_allowed(IP(127, 255, 255, 255), 0));
    CHECK(telnetd_allowed(IP(10, 0, 0, 0), 0));
    CHECK(telnetd_allowed(IP(10, 255, 255, 255), 0));
    CHECK(telnetd_allowed(IP(172, 16, 0, 0), 0));
    CHECK(telnetd_allowed(IP(172, 31, 255, 255), 0));
    CHECK(telnetd_allowed(IP(192, 168, 0, 0), 0));
    CHECK(telnetd_allowed(IP(192, 168, 255, 255), 0));
    CHECK(telnetd_allowed(IP(169, 254, 0, 0), 0));
    CHECK(telnetd_allowed(IP(169, 254, 255, 255), 0));
    // just outside
    CHECK(!telnetd_allowed(IP(9, 255, 255, 255), 0));
    CHECK(!telnetd_allowed(IP(11, 0, 0, 0), 0));
    CHECK(!telnetd_allowed(IP(172, 15, 255, 255), 0));
    CHECK(!telnetd_allowed(IP(172, 32, 0, 0), 0));
    CHECK(!telnetd_allowed(IP(192, 167, 255, 255), 0));
    CHECK(!telnetd_allowed(IP(192, 169, 0, 0), 0));
    CHECK(!telnetd_allowed(IP(169, 253, 255, 255), 0));
    CHECK(!telnetd_allowed(IP(169, 255, 0, 0), 0));
    CHECK(!telnetd_allowed(IP(126, 255, 255, 255), 0));
    CHECK(!telnetd_allowed(IP(128, 0, 0, 0), 0));
    CHECK(!telnetd_allowed(IP(8, 8, 8, 8), 0));
    CHECK(!telnetd_allowed(0, 0));
    // allow = any
    CHECK(telnetd_allowed(IP(8, 8, 8, 8), 1));
    CHECK(telnetd_allowed(IP(10, 1, 2, 3), 1));

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
