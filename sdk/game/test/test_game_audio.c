// Host tests for the game library's sound (task 9.17h1): synth effects and
// their step, against the fake audio backend. The thread is not started.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "fake_audio.h"
#include "fake_backend.h"
#include "game_internal.h"

// The card backend is linked but not used here.
int ace_gpu_open(int flags)
{
    (void)flags;
    errno = ENODEV;
    return -1;
}

static int checks, failures;

#define CHECK(cond) do {                                                      \
        checks++;                                                             \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                     \
    } while (0)

static void open_game(void)
{
    fake_reset();
    fa_reset();
    CHECK(game_open("test", 0) == 0);
}

static void step_at(int64_t ms)     // the clock at ms since the open, then one step
{
    gaudio_lock();
    gaudio_step(ms * 1000);
    gaudio_unlock();
}

static int count_kind(fa_kind k)
{
    int c = 0;
    for (int i = 0; i < fa_count(); i++)
        c += fa_get(i)->kind == k;
    return c;
}

static void test_not_open(void)
{
    fa_reset();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 100 };
    CHECK(game_sfx_play(&sx) == -1 && errno == EBADF);
    CHECK(game_beep() == -1 && errno == EBADF);
    game_sfx_stop(0);
    game_audio_pause(true);
    CHECK(fa_count() == 0);
}

static void test_bad_fields(void)
{
    open_game();
    game_sfx ok = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 100 };
    game_sfx b;
    b = ok; b.wave = 4;       CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.level = 101;    CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz = 19;        CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz = 20001;     CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz_end = 10;    CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz_end = 20001; CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    CHECK(game_sfx_play(NULL) == -1 && errno == EINVAL);
    CHECK(fa_count() == 0);
    game_close();
}

static void test_plain(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_TRIANGLE, .level = 70, .hz = 440, .ms = 100 };
    int h = game_sfx_play(&sx);
    CHECK(h >= 0);
    CHECK(fa_count() == 1 && fa_get(0)->kind == FA_PLAY);
    CHECK(fa_get(0)->prio == ACE_SYNTH_HIGH && fa_get(0)->wave == ACE_SYNTH_TRIANGLE);
    CHECK(fa_get(0)->hz == 440 && fa_get(0)->level == 70 && !fa_get(0)->has_env);
    step_at(99);
    CHECK(count_kind(FA_RELEASE) == 0 && count_kind(FA_SET) == 0);
    step_at(100);
    CHECK(count_kind(FA_RELEASE) == 1 && fa_get(1)->handle == fa_get(0)->handle);
    game_sfx_stop(h);                       // finished: stale, no call
    CHECK(count_kind(FA_RELEASE) == 1);
    game_close();

    open_game();
    sx.env.attack_ms = 10; sx.env.sustain = 100;
    CHECK(game_sfx_play(&sx) >= 0 && fa_get(0)->has_env);
    game_close();
}

static void test_slide(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .hz_end = 880, .ms = 100 };
    CHECK(game_sfx_play(&sx) >= 0);
    step_at(50);
    CHECK(count_kind(FA_SET) == 1);
    int hz = (int)fa_get(1)->hz;
    CHECK(hz >= 621 && hz <= 623);          // 440 * sqrt(2)
    step_at(50);                            // same hz: no new call
    CHECK(count_kind(FA_SET) == 1);
    step_at(100);
    CHECK(count_kind(FA_RELEASE) == 1);
    game_close();
}

static void test_held(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_NOISE, .level = 50, .hz = 440, .hz_end = 880, .ms = 0 };
    int h = game_sfx_play(&sx);
    CHECK(h >= 0);
    step_at(5000);
    CHECK(fa_count() == 1);                 // hz_end ignored, never released by itself
    game_sfx_set(h, 300, 20);
    CHECK(fa_count() == 2 && fa_get(1)->kind == FA_SET && fa_get(1)->hz == 300 && fa_get(1)->level == 20);
    game_sfx_stop(h);
    CHECK(count_kind(FA_RELEASE) == 1);
    game_sfx_set(h, 300, 20);               // stale: ignored
    game_sfx_stop(h);
    CHECK(fa_count() == 3);
    game_close();
}

static void test_set_stops_slide(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .hz_end = 880, .ms = 100 };
    int h = game_sfx_play(&sx);
    game_sfx_set(h, 500, 50);
    int n = fa_count();
    step_at(50);
    CHECK(fa_count() == n);                 // no slide step
    step_at(100);
    CHECK(count_kind(FA_RELEASE) == 1);     // still ends at ms
    game_close();
}

static void test_stolen(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .hz_end = 880, .ms = 100 };
    int h = game_sfx_play(&sx);
    fa_fail(FA_SET, ESTALE);
    step_at(50);
    CHECK(count_kind(FA_SET) == 1);
    step_at(60);                            // slot freed: no more calls
    CHECK(count_kind(FA_SET) == 1);
    game_sfx_stop(h);
    CHECK(count_kind(FA_RELEASE) == 0);     // stale handle
    game_close();
}

static void test_full(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 0 };
    int h[17];
    for (int i = 0; i < 16; i++) {
        h[i] = game_sfx_play(&sx);
        CHECK(h[i] >= 0);
    }
    CHECK(game_sfx_play(&sx) == -1 && errno == EBUSY);
    game_sfx_stop(h[3]);
    h[16] = game_sfx_play(&sx);
    CHECK(h[16] >= 0 && h[16] != h[3]);     // the slot is reused, its handle is new
    game_sfx_stop(h[3]);                    // the old handle is stale
    CHECK(count_kind(FA_RELEASE) == 1);
    game_audio_pause(true);
    CHECK(count_kind(FA_RELEASE) == 1 + 16);
    game_close();
    CHECK(count_kind(FA_RELEASE) == 1 + 16);   // nothing left to release
}

static void test_close_releases(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 0 };
    CHECK(game_sfx_play(&sx) >= 0);
    CHECK(game_sfx_play(&sx) >= 0);
    game_close();
    CHECK(count_kind(FA_RELEASE) == 2);
}

static void test_play_errors(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 0 };
    fa_fail(FA_PLAY, ENODEV);
    CHECK(game_sfx_play(&sx) == -1 && errno == ENODEV);
    fa_fail(FA_PLAY, 0);
    CHECK(game_sfx_play(&sx) >= 0);         // the failed one took no slot
    CHECK(game_beep() == 0 && count_kind(FA_BEEP) == 1);
    game_close();
}

int main(void)
{
    test_not_open();
    test_bad_fields();
    test_plain();
    test_slide();
    test_held();
    test_set_stops_slide();
    test_stolen();
    test_full();
    test_close_releases();
    test_play_errors();
    if (failures) {
        printf("test_game_audio: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("test_game_audio: all %d checks passed\n", checks);
    return 0;
}
