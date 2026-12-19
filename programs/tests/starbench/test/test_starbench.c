// Host tests of starbench's arguments and statistics (task 16.63a).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../starbench_stats.h"

static int parse(sb_args *a, int argc, ...)
{
    char *argv[8] = { "starbench" };
    __builtin_va_list ap;
    __builtin_va_start(ap, argc);
    for (int i = 1; i < argc; i++)
        argv[i] = __builtin_va_arg(ap, char *);
    __builtin_va_end(ap);
    return sb_parse_args(argc, argv, a);
}

static void test_args(void)
{
    sb_args a;
    assert(parse(&a, 1) == 0 && a.stars == 200 && a.seconds == 5);
    assert(parse(&a, 3, "-n", "0") == 0 && a.stars == 0 && a.seconds == 5);
    assert(parse(&a, 5, "-s", "60", "-n", "100") == 0 && a.stars == 100 && a.seconds == 60);
    assert(parse(&a, 3, "-n", "201") < 0);
    assert(parse(&a, 3, "-n", "-1") < 0);
    assert(parse(&a, 3, "-s", "0") < 0);
    assert(parse(&a, 3, "-s", "61") < 0);
    assert(parse(&a, 3, "-n", "12x") < 0);
    assert(parse(&a, 3, "-n", "") < 0);
    assert(parse(&a, 2, "-n") < 0);
    assert(parse(&a, 2, "x") < 0);
}

static void test_buckets(void)
{
    assert(sb_gap_bucket(0) == 0);
    assert(sb_gap_bucket(20000) == 0);
    assert(sb_gap_bucket(20001) == 1);
    assert(sb_gap_bucket(36000) == 1);
    assert(sb_gap_bucket(60000) == 2);
    assert(sb_gap_bucket(110000) == 3);
    assert(sb_gap_bucket(110001) == 4);
}

static void test_stats_and_report(void)
{
    sb_stats s;
    sb_stats_init(&s);
    sb_on_update(&s);
    sb_on_draw(&s, 1000000, 100);       // first draw: no gap
    sb_on_update(&s);
    sb_on_draw(&s, 1016000, 200);       // 16 ms, 1 update
    sb_on_update(&s);
    sb_on_update(&s);
    sb_on_draw(&s, 1050000, 300);       // 34 ms, 2 updates
    for (int i = 0; i < 6; i++)
        sb_on_update(&s);
    sb_on_draw(&s, 1200000, 600);       // 150 ms, 6 updates -> 4+
    sb_on_draw(&s, 1200000, 0);         // 0 ms, 0 updates
    assert(s.frames == 5 && s.updates == 10);
    assert(s.gap[0] == 2 && s.gap[1] == 1 && s.gap[4] == 1);
    assert(s.gap_max_us == 150000);
    assert(s.upf[0] == 1 && s.upf[1] == 1 && s.upf[2] == 1 && s.upf[4] == 1);

    char buf[512];
    FILE *f = fmemopen(buf, sizeof buf, "w");
    sb_args a = { 200, 5 };
    sb_report(f, &s, &a, 48);
    fclose(f);
    assert(strcmp(buf,
                  "starbench: 200 stars, 200 ms, ~240 bytes/frame\n"
                  "frames 5 (20.0 fps), updates 10, game_fps 48\n"
                  "gaps ms: <=20 2, <=36 1, <=60 0, <=110 0, >110 1, max 150\n"
                  "updates/frame: 0 1, 1 1, 2 1, 3 0, 4+ 1\n") == 0);
}

static void test_empty_report(void)
{
    sb_stats s;
    sb_stats_init(&s);
    char buf[512];
    FILE *f = fmemopen(buf, sizeof buf, "w");
    sb_args a = { 0, 1 };
    sb_report(f, &s, &a, 0);
    fclose(f);
    assert(strstr(buf, "frames 0 (0.0 fps)"));
}

int main(void)
{
    test_args();
    test_buckets();
    test_stats_and_report();
    test_empty_report();
    printf("test_starbench: ok\n");
    return 0;
}
