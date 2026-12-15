// Host test for remote.c.
#include <stdio.h>

#include "remote.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define IP(a, b, c, d) ((uint32_t)(a) << 24 | (b) << 16 | (c) << 8 | (d))

int main(void)
{
    // inside, at both edges of each private range
    CHECK(remote_allowed(IP(127, 0, 0, 1), 0));
    CHECK(remote_allowed(IP(127, 255, 255, 255), 0));
    CHECK(remote_allowed(IP(10, 0, 0, 0), 0));
    CHECK(remote_allowed(IP(10, 255, 255, 255), 0));
    CHECK(remote_allowed(IP(172, 16, 0, 0), 0));
    CHECK(remote_allowed(IP(172, 31, 255, 255), 0));
    CHECK(remote_allowed(IP(192, 168, 0, 0), 0));
    CHECK(remote_allowed(IP(192, 168, 255, 255), 0));
    CHECK(remote_allowed(IP(169, 254, 0, 0), 0));
    CHECK(remote_allowed(IP(169, 254, 255, 255), 0));
    // just outside
    CHECK(!remote_allowed(IP(9, 255, 255, 255), 0));
    CHECK(!remote_allowed(IP(11, 0, 0, 0), 0));
    CHECK(!remote_allowed(IP(172, 15, 255, 255), 0));
    CHECK(!remote_allowed(IP(172, 32, 0, 0), 0));
    CHECK(!remote_allowed(IP(192, 167, 255, 255), 0));
    CHECK(!remote_allowed(IP(192, 169, 0, 0), 0));
    CHECK(!remote_allowed(IP(169, 253, 255, 255), 0));
    CHECK(!remote_allowed(IP(169, 255, 0, 0), 0));
    CHECK(!remote_allowed(IP(126, 255, 255, 255), 0));
    CHECK(!remote_allowed(IP(128, 0, 0, 0), 0));
    CHECK(!remote_allowed(IP(8, 8, 8, 8), 0));
    CHECK(!remote_allowed(0, 0));
    // allow = any
    CHECK(remote_allowed(IP(8, 8, 8, 8), 1));
    CHECK(remote_allowed(IP(10, 1, 2, 3), 1));

    // secure_equal
    CHECK(remote_secure_equal("abc", 3, "abc", 3));
    CHECK(!remote_secure_equal("abc", 3, "abd", 3));
    CHECK(!remote_secure_equal("ab", 2, "abc", 3));    // a prefix
    CHECK(!remote_secure_equal("abcd", 4, "abc", 3));  // longer
    CHECK(!remote_secure_equal("", 0, "abc", 3));
    CHECK(remote_secure_equal("", 0, "", 0));

    // parse_port
    int p = 0;
    CHECK(remote_parse_port("1", &p) == 0 && p == 1);
    CHECK(remote_parse_port("65535", &p) == 0 && p == 65535);
    CHECK(remote_parse_port("2222", &p) == 0 && p == 2222);
    CHECK(remote_parse_port("0", &p) == -1);
    CHECK(remote_parse_port("65536", &p) == -1);
    CHECK(remote_parse_port("", &p) == -1);
    CHECK(remote_parse_port("23x", &p) == -1);
    CHECK(remote_parse_port("-1", &p) == -1);
    CHECK(remote_parse_port(" 23", &p) == -1);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
