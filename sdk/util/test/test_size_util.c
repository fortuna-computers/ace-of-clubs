#include "size_util.h"

#include <errno.h>
#include <stdio.h>

static int failed;

static void ok(const char *in, uint32_t want)
{
    uint32_t got = 0;
    if (size_parse(in, &got) != 0 || got != want) {
        printf("FAIL: size_parse(\"%s\") = %lu, want %lu\n", in, (unsigned long)got,
               (unsigned long)want);
        failed++;
    }
}

static void bad(const char *in)
{
    uint32_t got = 7;
    errno = 0;
    if (size_parse(in, &got) != -1 || errno != EINVAL) {
        printf("FAIL: size_parse(\"%s\") should fail with EINVAL\n", in);
        failed++;
    }
}

int main(void)
{
    ok("64K", 65536);
    ok("1M", 1048576);
    ok("1m", 1048576);
    ok("512k", 524288);
    ok("65536", 65536);
    ok("0", 0);
    ok("4095M", 4095u * 1048576u);
    bad("");
    bad("K");
    bad("1.5M");
    bad("-1M");
    bad("1G");
    bad("1KB");
    bad("1M ");
    bad(" 1M");
    bad("99999999999");
    bad("4096M");
    bad("4294967296");
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
