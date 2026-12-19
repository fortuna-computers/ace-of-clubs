// Host unit tests for the screen saver's rules (wm_saver.c, task 9.29b).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>

#include "wm_saver.h"

static wm_saver_state make(const char *name, const char *minutes, long now)
{
    wm_saver_state s = { .pid = -1 };
    bool bad;
    wm_saver_configure(&s, name, minutes, now, &bad);
    assert(!bad);
    return s;
}

static void test_due(void)
{
    wm_saver_state s = make("starfield", "2", 1000);
    assert(s.idle_ms == 120000);
    assert(!wm_saver_due(&s, 1000 + 119999, false));
    assert(wm_saver_due(&s, 1000 + 120000, false));
    assert(!wm_saver_due(&s, 1000 + 120000, true));      // lent
    wm_saver_started(&s, 5);
    assert(!wm_saver_due(&s, 1000 + 999999, false));     // running
    assert(wm_saver_timeout(&s, 1000 + 999999) == -1);
}

static void test_input(void)
{
    wm_saver_state s = make("starfield", "1", 0);
    wm_saver_input(&s, 50000);
    assert(!wm_saver_due(&s, 60000, false));
    assert(wm_saver_due(&s, 110000, false));
}

static void test_failed_start(void)
{
    wm_saver_state s = make("starfield", "1", 0);
    assert(wm_saver_due(&s, 60000, false));
    wm_saver_started(&s, -1);
    assert(s.tried && s.pid == -1);
    assert(!wm_saver_due(&s, 600000, false));
    assert(wm_saver_timeout(&s, 600000) == -1);
    wm_saver_input(&s, 600000);
    assert(!s.tried);
    assert(wm_saver_due(&s, 660000, false));
}

static void test_off(void)
{
    wm_saver_state s = make("starfield", "0", 0);
    assert(!wm_saver_due(&s, 99999999, false));
    assert(wm_saver_timeout(&s, 0) == -1);
    s = make("none", "1", 0);
    assert(!wm_saver_due(&s, 99999999, false));
    s = make("", "1", 0);
    assert(!wm_saver_due(&s, 99999999, false));
    s = make(NULL, NULL, 0);
    assert(!wm_saver_due(&s, 99999999, false));
}

static void test_minutes(void)
{
    wm_saver_state s = { .pid = -1 };
    bool bad;
    wm_saver_configure(&s, "starfield", "", 0, &bad);
    assert(!bad && s.idle_ms == 10 * 60000L);
    wm_saver_configure(&s, "starfield", "abc", 0, &bad);
    assert(bad && s.idle_ms == 10 * 60000L);
    wm_saver_configure(&s, "starfield", "-3", 0, &bad);
    assert(bad && s.idle_ms == 10 * 60000L);
    wm_saver_configure(&s, "starfield", "5x", 0, &bad);
    assert(bad);
    wm_saver_configure(&s, "starfield", "15", 0, &bad);
    assert(!bad && s.idle_ms == 15 * 60000L);
}

static void test_timeout(void)
{
    wm_saver_state s = make("starfield", "1", 1000);
    assert(wm_saver_timeout(&s, 1000) == 60000);
    assert(wm_saver_timeout(&s, 31000) == 30000);
    assert(wm_saver_timeout(&s, 61000) == 0);
    assert(wm_saver_timeout(&s, 90000) == 0);
}

static void test_ended(void)
{
    wm_saver_state s = make("starfield", "1", 0);
    wm_saver_started(&s, 7);
    assert(!wm_saver_ended(&s, 8, 70000));     // another program
    assert(s.pid == 7);
    assert(wm_saver_ended(&s, 7, 70000));
    assert(s.pid == -1);
    assert(!wm_saver_due(&s, 100000, false));  // counts from its end
    assert(wm_saver_due(&s, 130000, false));
    assert(!wm_saver_ended(&s, 7, 130000));    // twice
}

static void test_name(void)
{
    assert(wm_saver_name_ok("starfield"));
    assert(wm_saver_name_ok("my-saver_2.elf"));
    assert(!wm_saver_name_ok(""));
    assert(!wm_saver_name_ok(NULL));
    assert(!wm_saver_name_ok(".."));
    assert(!wm_saver_name_ok("."));
    assert(!wm_saver_name_ok("../x"));
    assert(!wm_saver_name_ok("a/b"));
    assert(!wm_saver_name_ok("a b"));
    assert(!wm_saver_name_ok("0123456789012345678901234567890123456789"));
}

int main(void)
{
    test_due();
    test_input();
    test_failed_start();
    test_off();
    test_minutes();
    test_timeout();
    test_ended();
    test_name();
    printf("test_wm_saver: all passed\n");
    return 0;
}
