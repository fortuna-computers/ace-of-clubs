// Host unit tests for lending the card (wm_lend.c, task 9.17d). Run with
// `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include "wm_lend.h"

static void test_ask(void)
{
    wm_lend_state s = { 0 };
    assert(wm_lend_ask(&s, 7, false, true, false) == EPERM);   // not its window
    assert(wm_lend_ask(&s, 7, true, false, false) == EPERM);   // not focused
    assert(wm_lend_ask(&s, 7, true, true, true) == EBUSY);     // a shot runs
    assert(s.kind == WM_LEND_NONE);
    assert(wm_lend_timeout(&s, 0) == -1);

    assert(wm_lend_ask(&s, 7, true, true, false) == 0);
    assert(s.kind == WM_LEND_LENT && s.client == 7);
    assert(wm_lend_ask(&s, 7, true, true, false) == EBUSY);    // on twice
    assert(wm_lend_ask(&s, 8, true, true, false) == EBUSY);    // another client
    assert(wm_lend_ask(&s, 8, false, false, false) == EBUSY);
    assert(s.client == 7);
    assert(!wm_lend_retake_due(&s, 1000));
}

static void test_give_back(void)
{
    wm_lend_state s = { 0 };
    assert(wm_lend_give_back(&s, 7, 0) == EINVAL);   // nobody holds it
    assert(wm_lend_ask(&s, 7, true, true, false) == 0);
    assert(wm_lend_give_back(&s, 8, 0) == EINVAL);   // not the holder
    assert(s.kind == WM_LEND_LENT);
    assert(wm_lend_give_back(&s, 7, 100) == 0);
    assert(s.kind == WM_LEND_RETAKING);
    assert(wm_lend_give_back(&s, 7, 100) == EINVAL); // off twice
    assert(wm_lend_ask(&s, 8, true, true, false) == EBUSY);   // not back yet
    assert(wm_lend_retake_due(&s, 100));
    assert(wm_lend_timeout(&s, 100) == 0);
}

static void test_retake(void)
{
    wm_lend_state s = { 0 };
    wm_lend_ask(&s, 7, true, true, false);
    wm_lend_give_back(&s, 7, 1000);
    assert(!wm_lend_retake_result(&s, false, 1000));   // busy: again in 50 ms
    assert(!wm_lend_retake_due(&s, 1049));
    assert(wm_lend_timeout(&s, 1010) == 40);
    assert(wm_lend_retake_due(&s, 1050));
    long now = 1050;
    while (now - 1000 < WM_LEND_SLOW_MS) {   // every 50 ms for 1 s, never logged
        assert(!wm_lend_retake_result(&s, false, now));
        now += WM_LEND_RETRY_MS;
        assert(wm_lend_retake_due(&s, now));
    }
    assert(wm_lend_retake_result(&s, false, now));      // past 1 s: logged once
    assert(!wm_lend_retake_due(&s, now + 999));
    assert(wm_lend_retake_due(&s, now + 1000));
    assert(!wm_lend_retake_result(&s, false, now + 1000));   // not logged again
    assert(wm_lend_timeout(&s, now + 1000) == 1000);
    assert(!wm_lend_retake_result(&s, true, now + 2000));
    assert(s.kind == WM_LEND_NONE);
    assert(!wm_lend_retake_due(&s, now + 5000));
    assert(wm_lend_ask(&s, 8, true, true, false) == 0);   // lent again
}

int main(void)
{
    test_ask();
    test_give_back();
    test_retake();
    printf("test_wm_lend: all passed\n");
    return 0;
}
