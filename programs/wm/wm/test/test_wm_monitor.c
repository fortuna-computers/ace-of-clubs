// Host unit tests for the system monitor's rules (wm_monitor_data.c, task 9.18b).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "wm_monitor_data.h"

static void check_size(uint64_t bytes, const char *want)
{
    char b[16];
    mon_size_text(bytes, b, sizeof b);
    if (strcmp(b, want) != 0)
        printf("size %llu: got \"%s\", want \"%s\"\n", (unsigned long long)bytes, b, want);
    assert(strcmp(b, want) == 0);
}

static void check_str(const char *got, const char *want)
{
    if (strcmp(got, want) != 0)
        printf("got \"%s\", want \"%s\"\n", got, want);
    assert(strcmp(got, want) == 0);
}

static void test_history(void)
{
    mon_hist h = { 0 };
    assert(mon_hist_at(&h, 0) == 0 && mon_hist_at(&h, MON_HIST - 1) == 0);
    mon_hist_push(&h, 7);
    assert(mon_hist_at(&h, MON_HIST - 1) == 7 && mon_hist_at(&h, MON_HIST - 2) == 0);
    for (int i = 1; i <= 125; i++)
        mon_hist_push(&h, i % 101);
    // The last 120 of 1..125 (and the 7 before it is long gone), in order.
    for (int c = 0; c < MON_HIST; c++)
        assert(mon_hist_at(&h, c) == (6 + c) % 101);
    mon_hist_push(&h, 500);
    assert(mon_hist_at(&h, MON_HIST - 1) == 100);
    assert(mon_hist_at(&h, -1) == 0 && mon_hist_at(&h, MON_HIST) == 0);
}

static void test_cpu(void)
{
    ace_cpu_times_t a = { 0 }, b = { 0 };
    assert(mon_cpu_percent(&a, &a) == 0);   // no time passed: no division by zero
    b.busy_us[0] = 500000; b.total_us[0] = 1000000;
    b.busy_us[1] = 0;      b.total_us[1] = 1000000;
    assert(mon_cpu_percent(&a, &b) == 25);  // both cores summed
    b.busy_us[0] = 5000000;
    assert(mon_cpu_percent(&a, &b) == 100); // busy over total: clock skew
    ace_cpu_times_t back = b;
    assert(mon_cpu_percent(&b, &a) == 0);   // time going backwards
    (void)back;
}

static void test_percent(void)
{
    assert(mon_heap_percent(0, 0) == 0);
    assert(mon_heap_percent(100, 200) == 0);
    assert(mon_heap_percent(200, 110) == 45);
    assert(mon_percent(5, 0) == 0 && mon_percent(9, 4) == 100);
}

static void test_sizes(void)
{
    check_size(0, "0K");
    check_size(1023, "0K");
    check_size(176 * 1024, "176K");
    check_size(7 * 1048576ULL, "7.0M");
    check_size(15 * 1048576ULL, "15M");
    check_size(15ULL << 30, "15G");
    check_size((12ULL << 30) / 10, "1.2G");
}

static void test_labels(void)
{
    char b[MON_LABEL_MAX];
    mon_temp_label(true, 415, b, sizeof b);
    check_str(b, "Temp 41.5 C");
    mon_temp_label(true, -15, b, sizeof b);
    check_str(b, "Temp -1.5 C");
    mon_temp_label(false, 0, b, sizeof b);
    check_str(b, "Temp -");
    mon_cpu_label(23, b, sizeof b);
    check_str(b, "CPU 23%");
    mon_mem_label("RAM", 45, 176 * 1024, b, sizeof b);
    check_str(b, "RAM 45% 176K free");
    mon_mem_label("PSRAM", 12, 7 * 1048576ULL, b, sizeof b);
    check_str(b, "PSRAM 12% 7.0M free");
    mon_sd_label(15ULL << 30, (15ULL << 30) - (12ULL << 30) / 10, b, sizeof b);
    check_str(b, "SD 1.2G / 15G");
    mon_sd_label(0, 0, b, sizeof b);
    check_str(b, "No SD card");
}

static bool inside(mon_rect in, mon_rect out)
{
    return in.x >= out.x && in.y >= out.y && in.x + in.w <= out.x + out.w
           && in.y + in.h <= out.y + out.h;
}

static bool apart(mon_rect a, mon_rect b)
{
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

static void test_layout(void)
{
    const int widths[] = { 640, 424 };
    for (int s = 0; s < 2; s++) {
        mon_layout l;
        mon_layout_make(widths[s], 16, &l);
        mon_rect all[2 * MON_CHARTS + 9];
        int n = 0;
        for (int i = 0; i < MON_CHARTS; i++) {
            all[n++] = l.label[i];
            all[n++] = l.chart[i];
        }
        all[n++] = l.ram; all[n++] = l.tmp;
        all[n++] = l.temp; all[n++] = l.up; all[n++] = l.host; all[n++] = l.ip;
        all[n++] = l.pub; all[n++] = l.sd_label; all[n++] = l.sd_bar;
        assert(l.panel.x >= 0 && l.panel.x + l.panel.w <= widths[s]);
        assert(l.panel.y >= 16);
        for (int i = 0; i < n; i++) {
            assert(inside(all[i], l.panel));
            for (int j = i + 1; j < n; j++)
                assert(apart(all[i], all[j]));
        }
    }
}

int main(void)
{
    test_history();
    test_cpu();
    test_percent();
    test_sizes();
    test_labels();
    test_layout();
    puts("test_wm_monitor: ok");
    return 0;
}
