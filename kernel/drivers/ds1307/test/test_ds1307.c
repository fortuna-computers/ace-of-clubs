// Host unit tests for the DS1307 register codec (ds1307_regs.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ds1307_regs.h"

static struct tm date(int year, int month, int day, int hour, int min, int sec)
{
    return (struct tm){ .tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day,
                        .tm_hour = hour, .tm_min = min, .tm_sec = sec };
}

static void test_decode_24_hour(void)
{
    // 2026-12-04 (Friday = 6) 14:30:59
    const uint8_t regs[DS1307_REG_COUNT] = { 0x59, 0x30, 0x14, 0x06, 0x04, 0x12, 0x26 };
    struct tm t;
    assert(ds1307_regs_decode(regs, &t));
    assert(t.tm_year == 126 && t.tm_mon == 11 && t.tm_mday == 4);
    assert(t.tm_hour == 14 && t.tm_min == 30 && t.tm_sec == 59);
    assert(t.tm_wday == 5 && t.tm_isdst == 0);
}

static void test_decode_12_hour(void)
{
    uint8_t regs[DS1307_REG_COUNT] = { 0x00, 0x00, 0, 0x01, 0x01, 0x01, 0x26 };
    struct tm t;
    regs[2] = 0x40 | 0x12;          // 12 AM
    assert(ds1307_regs_decode(regs, &t) && t.tm_hour == 0);
    regs[2] = 0x40 | 0x20 | 0x12;   // 12 PM
    assert(ds1307_regs_decode(regs, &t) && t.tm_hour == 12);
    regs[2] = 0x40 | 0x20 | 0x01;   // 1 PM
    assert(ds1307_regs_decode(regs, &t) && t.tm_hour == 13);
    regs[2] = 0x40 | 0x11;          // 11 AM
    assert(ds1307_regs_decode(regs, &t) && t.tm_hour == 11);
    regs[2] = 0x40 | 0x00;          // hour 0 does not exist in 12-hour mode
    assert(!ds1307_regs_decode(regs, &t));
}

static void test_halted_clock_is_not_set(void)
{
    // A new chip: 2000-01-01 00:00:00 with CH set.
    const uint8_t regs[DS1307_REG_COUNT] = { 0x80, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00 };
    struct tm t;
    assert(!ds1307_regs_decode(regs, &t));
}

static void test_garbage_is_not_set(void)
{
    const uint8_t good[DS1307_REG_COUNT] = { 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x26 };
    struct tm t;
    assert(ds1307_regs_decode(good, &t));

    // Each register in turn made invalid.
    const struct { int reg; uint8_t value; } bad[] = {
        { 0, 0x5A }, { 0, 0x60 },   // seconds: not BCD, 60
        { 1, 0x60 }, { 1, 0x0F },   // minutes
        { 2, 0x24 }, { 2, 0x1A },   // hours (24-hour mode)
        { 3, 0x00 }, { 3, 0x08 },   // weekday 1..7
        { 4, 0x00 }, { 4, 0x32 },   // day
        { 5, 0x00 }, { 5, 0x13 },   // month
        { 6, 0xA0 },                // year
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        uint8_t regs[DS1307_REG_COUNT];
        memcpy(regs, good, sizeof regs);
        regs[bad[i].reg] = bad[i].value;
        if (ds1307_regs_decode(regs, &t)) {
            fprintf(stderr, "register %d = %02X accepted\n", bad[i].reg, bad[i].value);
            assert(0);
        }
    }
}

static void test_decode_checks_days_in_month(void)
{
    uint8_t regs[DS1307_REG_COUNT] = { 0x00, 0x00, 0x00, 0x01, 0x29, 0x02, 0x26 };
    struct tm t;
    assert(!ds1307_regs_decode(regs, &t));   // 2026-02-29
    regs[6] = 0x28;
    assert(ds1307_regs_decode(regs, &t));    // 2028-02-29
    regs[4] = 0x31;
    regs[5] = 0x04;
    assert(!ds1307_regs_decode(regs, &t));   // April 31
}

static void test_encode(void)
{
    struct tm t = date(2026, 12, 4, 14, 30, 59);
    t.tm_wday = 3;   // wrong on purpose: the weekday is computed
    uint8_t regs[DS1307_REG_COUNT];
    assert(ds1307_regs_encode(&t, regs));
    const uint8_t expected[DS1307_REG_COUNT] = { 0x59, 0x30, 0x14, 0x06, 0x04, 0x12, 0x26 };
    assert(memcmp(regs, expected, sizeof regs) == 0);
}

static void test_encode_weekdays(void)
{
    const struct { int year, month, day, reg; } days[] = {
        { 2000, 1, 1, 7 },     // Saturday
        { 2000, 2, 29, 3 },    // Tuesday
        { 2024, 3, 1, 6 },     // Friday
        { 2099, 12, 31, 5 },   // Thursday
        { 2026, 1, 4, 1 },     // Sunday
    };
    for (size_t i = 0; i < sizeof days / sizeof days[0]; i++) {
        struct tm t = date(days[i].year, days[i].month, days[i].day, 0, 0, 0);
        uint8_t regs[DS1307_REG_COUNT];
        assert(ds1307_regs_encode(&t, regs));
        assert(regs[3] == days[i].reg);
    }
}

static void test_encode_rejects_bad_dates(void)
{
    const struct tm bad[] = {
        date(1999, 12, 31, 0, 0, 0), date(2100, 1, 1, 0, 0, 0), date(2026, 2, 29, 0, 0, 0),
        date(2026, 13, 1, 0, 0, 0), date(2026, 1, 0, 0, 0, 0), date(2026, 1, 1, 24, 0, 0),
        date(2026, 1, 1, 0, 60, 0), date(2026, 1, 1, 0, 0, 60), date(2026, 1, 1, -1, 0, 0),
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        uint8_t regs[DS1307_REG_COUNT] = { 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE };
        assert(!ds1307_regs_encode(&bad[i], regs));
        assert(regs[0] == 0xEE);   // left alone
    }
}

static void test_round_trip(void)
{
    struct tm in = date(2099, 12, 31, 23, 59, 59), out;
    uint8_t regs[DS1307_REG_COUNT];
    assert(ds1307_regs_encode(&in, regs));
    assert(ds1307_regs_decode(regs, &out));
    assert(out.tm_year == in.tm_year && out.tm_mon == in.tm_mon && out.tm_mday == in.tm_mday);
    assert(out.tm_hour == 23 && out.tm_min == 59 && out.tm_sec == 59 && out.tm_wday == 4);
}

int main(void)
{
    test_decode_24_hour();
    test_decode_12_hour();
    test_halted_clock_is_not_set();
    test_garbage_is_not_set();
    test_decode_checks_days_in_month();
    test_encode();
    test_encode_weekdays();
    test_encode_rejects_bad_dates();
    test_round_trip();
    printf("ds1307: all tests passed\n");
    return 0;
}
