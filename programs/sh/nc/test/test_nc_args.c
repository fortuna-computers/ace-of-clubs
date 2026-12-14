// Host test for nc_args.c.
#include <stdio.h>
#include <string.h>

#include "nc_args.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define PARSE(a, ...) ({ char *v[] = { "nc", __VA_ARGS__ }; nc_parse_args((int)(sizeof v / sizeof *v), v, &(a)); })

int main(void)
{
    nc_args_t a;
    CHECK(PARSE(a, "host", "80") == 0 && !a.listen && strcmp(a.host, "host") == 0 && a.port_lo == 80 && a.port_hi == 80);
    CHECK(PARSE(a, "-l", "5000") == 0 && a.listen && a.host == NULL && a.port_lo == 5000);
    CHECK(PARSE(a, "-u", "h", "53") == 0 && a.udp);
    CHECK(PARSE(a, "-4", "h", "1") == 0 && a.family == 4);
    CHECK(PARSE(a, "-6", "h", "1") == 0 && a.family == 6);
    CHECK(PARSE(a, "-46", "h", "1") == -1);
    CHECK(PARSE(a, "-4", "-6", "h", "1") == -1);
    CHECK(PARSE(a, "-w", "5", "h", "1") == 0 && a.timeout == 5);
    CHECK(PARSE(a, "-w5", "h", "1") == 0 && a.timeout == 5);
    CHECK(PARSE(a, "-uvw", "7", "h", "1") == 0 && a.udp && a.verbose && a.timeout == 7);
    CHECK(PARSE(a, "-w", "0", "h", "1") == -1);
    CHECK(PARSE(a, "-w", "x", "h", "1") == -1);
    CHECK(PARSE(a, "-w") == -1);
    CHECK(PARSE(a, "-z", "h", "20-25") == 0 && a.scan && a.port_lo == 20 && a.port_hi == 25);
    CHECK(PARSE(a, "-zv", "h", "7") == 0 && a.scan && a.verbose);
    CHECK(PARSE(a, "-uv", "h", "7") == 0 && a.udp && a.verbose);
    CHECK(PARSE(a, "h", "1") == 0 && a.port_lo == 1);
    CHECK(PARSE(a, "h", "65535") == 0 && a.port_lo == 65535);
    // errors
    CHECK(PARSE(a, "h", "0") == -1);
    CHECK(PARSE(a, "h", "65536") == -1);
    CHECK(PARSE(a, "h", "x") == -1);
    CHECK(PARSE(a, "h", "1-2") == -1);          // range without -z
    CHECK(PARSE(a, "-z", "h", "5-4") == -1);    // hi < lo
    CHECK(PARSE(a, "-z", "h", "-4") == -1);
    CHECK(PARSE(a, "-z", "h", "1-") == -1);
    CHECK(PARSE(a, "-z", "-l", "1") == -1);
    CHECK(PARSE(a, "-z", "-u", "h", "1") == -1);
    CHECK(PARSE(a, "-q", "h", "1") == -1);
    CHECK(PARSE(a, "-l") == -1);
    CHECK(PARSE(a, "-l", "1", "2") == -1);
    CHECK(PARSE(a, "-l", "1-2") == -1);
    CHECK(PARSE(a, "h") == -1);
    CHECK(PARSE(a, "h", "1", "2") == -1);
    { char *v[] = { "nc" }; CHECK(nc_parse_args(1, v, &a) == -1); }
    printf("test_nc_args: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
