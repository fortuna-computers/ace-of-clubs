// Host unit tests for parsing typed dates and times (clock_parse.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "clock_parse.h"

static void test_date(void)
{
    struct tm t = { .tm_hour = 7 };
    assert(clock_parse_date("2026-12-04", &t) == NULL);
    assert(t.tm_year == 126 && t.tm_mon == 11 && t.tm_mday == 4);
    assert(t.tm_hour == 7);   // other fields left alone

    assert(clock_parse_date("  2026-1-4\t", &t) == NULL);
    assert(t.tm_mon == 0 && t.tm_mday == 4);
    assert(clock_parse_date("2000-01-01", &t) == NULL);
    assert(clock_parse_date("2099-12-31", &t) == NULL);
}

static void test_date_leap_days(void)
{
    struct tm t;
    assert(clock_parse_date("2028-02-29", &t) == NULL);
    assert(clock_parse_date("2000-02-29", &t) == NULL);   // divisible by 400
    assert(clock_parse_date("2026-02-29", &t) != NULL);
    assert(clock_parse_date("2026-04-31", &t) != NULL);
}

static void test_date_rejects(void)
{
    const char *bad[] = {
        "", "2026", "26-12-04", "2026/12/04", "2026-12", "2026-12-04x", "2026-012-04",
        "2026-12-004", "02026-12-04", "2026--04", "-2026-12-04", "2026-12-04 10:00",
        "1999-12-31", "2100-01-01", "2026-00-10", "2026-13-01", "2026-12-00", "2026-12-32",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        struct tm t = { .tm_year = 1 };
        if (clock_parse_date(bad[i], &t) == NULL) {
            fprintf(stderr, "date \"%s\" accepted\n", bad[i]);
            assert(0);
        }
        assert(t.tm_year == 1);   // untouched
    }
}

static void test_date_messages(void)
{
    struct tm t;
    assert(strstr(clock_parse_date("12/04/2026", &t), "YYYY-MM-DD"));
    assert(strstr(clock_parse_date("1990-01-01", &t), "2000 to 2099"));
    assert(strstr(clock_parse_date("2026-13-01", &t), "month"));
    assert(strstr(clock_parse_date("2026-02-30", &t), "day"));
}

static void test_time(void)
{
    struct tm t = { .tm_mday = 9, .tm_sec = 42 };
    assert(clock_parse_time("14:30", &t) == NULL);
    assert(t.tm_hour == 14 && t.tm_min == 30 && t.tm_sec == 0);   // seconds 0
    assert(t.tm_mday == 9);

    assert(clock_parse_time(" 9:05:07 ", &t) == NULL);
    assert(t.tm_hour == 9 && t.tm_min == 5 && t.tm_sec == 7);
    assert(clock_parse_time("0:0", &t) == NULL);
    assert(clock_parse_time("23:59:59", &t) == NULL);
}

static void test_time_rejects(void)
{
    const char *bad[] = {
        "", "14", "14:", "14:30:", ":30", "14-30", "14:3a", "14:30:00:00", "014:30",
        "14:300", "2pm", "24:00", "12:60", "12:30:60", "-1:00", "14 :30",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        struct tm t = { .tm_hour = 99 };
        if (clock_parse_time(bad[i], &t) == NULL) {
            fprintf(stderr, "time \"%s\" accepted\n", bad[i]);
            assert(0);
        }
        assert(t.tm_hour == 99);   // untouched
    }
}

static void test_utc_offset(void)
{
    const struct { const char *text; int minutes; } good[] = {
        { "-03:00", -180 }, { "+05:30", 330 }, { "+00:00", 0 }, { "-00:00", 0 },
        { "+14:00", 840 }, { "-12:00", -720 }, { "-03:30", -210 },
    };
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++) {
        int m = 12345;
        if (clock_parse_utc_offset(good[i].text, &m) != NULL || m != good[i].minutes) {
            fprintf(stderr, "offset \"%s\" wrong\n", good[i].text);
            assert(0);
        }
    }
    const char *bad[] = {
        "", "3", "-3", "-03", "03:00", "-03:60", "+15:00", "-13:00", "-03:00x", " -03:00",
        "-03:00 ", "+14:01", "-12:01", "-3:00", "-03:0", "bogus", "+", "-03:000", "+-03:00",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        int m = 12345;
        if (clock_parse_utc_offset(bad[i], &m) == NULL) {
            fprintf(stderr, "offset \"%s\" accepted\n", bad[i]);
            assert(0);
        }
        assert(m == 12345);
    }
}

static void test_tz_string(void)
{
    const struct { int minutes; const char *tz; } cases[] = {
        { 0, "UTC0" }, { -180, "UTC+3" }, { 180, "UTC-3" }, { 330, "UTC-5:30" },
        { 840, "UTC-14" }, { -720, "UTC+12" }, { -210, "UTC+3:30" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char buf[CLOCK_TZ_MAX];
        clock_tz_string(cases[i].minutes, buf);
        if (strcmp(buf, cases[i].tz) != 0) {
            fprintf(stderr, "tz for %d: \"%s\", wanted \"%s\"\n", cases[i].minutes, buf,
                    cases[i].tz);
            assert(0);
        }
    }
}

static void test_timegm(void)
{
    struct tm t = { .tm_year = 100, .tm_mon = 0, .tm_mday = 1 };   // 2000-01-01
    assert(clock_timegm(&t) == 946684800);
    t = (struct tm){ .tm_year = 70, .tm_mon = 0, .tm_mday = 1 };
    assert(clock_timegm(&t) == 0);
    t = (struct tm){ .tm_year = 124, .tm_mon = 1, .tm_mday = 29, .tm_hour = 12, .tm_min = 30,
                     .tm_sec = 15 };   // 2024-02-29 12:30:15
    assert(clock_timegm(&t) == 1709209815);
    t = (struct tm){ .tm_year = 199, .tm_mon = 11, .tm_mday = 31, .tm_hour = 23, .tm_min = 59,
                     .tm_sec = 59 };   // 2099-12-31 23:59:59
    assert(clock_timegm(&t) == 4102444799LL);
}

int main(void)
{
    test_tz_string();
    test_timegm();
    test_date();
    test_date_leap_days();
    test_date_rejects();
    test_date_messages();
    test_time();
    test_time_rejects();
    test_utc_offset();
    printf("clock: all tests passed\n");
    return 0;
}
