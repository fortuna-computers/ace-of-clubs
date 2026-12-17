// Host tests of Lander's rules (task 9.4e3): lander_rules.c.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../lander_rules.h"

static bool near(float a, float b)
{
    return fabsf(a - b) < 0.001f;
}

// A ship just above the middle of pad p, upright and slow, ready to touch down.
static void over_pad(lander_t *l, int p)
{
    float x = 10.0f * l->pad_start[p] + 5.0f * l->pad_len[p];
    l->x = x;
    l->vx = 0;
    l->vy = 0.2f;
    l->angle = 0;
    l->state = LANDER_FLYING;
    l->y = l->terrain[l->pad_start[p]] - 6.0f - 0.5f;   // feet half a pixel above
    lander_events(l);
}

static void test_terrain(void)
{
    lander_t a, b, c;
    lander_init(&a, 42);
    lander_init(&b, 42);
    lander_init(&c, 43);
    assert(memcmp(a.terrain, b.terrain, sizeof a.terrain) == 0);
    assert(memcmp(a.terrain, c.terrain, sizeof a.terrain) != 0);
    for (int seed = 1; seed < 200; seed++) {
        lander_init(&a, seed);
        for (int i = 0; i < LANDER_POINTS; i++)
            assert(a.terrain[i] >= LANDER_YMIN && a.terrain[i] <= LANDER_YMAX);
        assert(a.pad_len[0] == 4 && a.pad_len[1] == 3);
        for (int p = 0; p < 2; p++) {       // flat, inside the field
            int s = a.pad_start[p];
            assert(s >= 1 && s + a.pad_len[p] <= LANDER_POINTS - 1);
            for (int i = s; i <= s + a.pad_len[p]; i++)
                assert(a.terrain[i] == a.terrain[s]);
        }
        int e0 = a.pad_start[0] + a.pad_len[0], e1 = a.pad_start[1] + a.pad_len[1];
        assert(e0 < a.pad_start[1] || e1 < a.pad_start[0]);     // no overlap
    }
}

static void test_start_and_fall(void)
{
    lander_t l;
    lander_init(&l, 5);
    assert(l.ships == 3 && l.score == 0 && l.fuel == 1000 && l.angle == 0);
    assert(near(l.x, 40) && near(l.y, 30) && near(l.vx, 0.4f) && near(l.vy, 0));
    for (int i = 0; i < 50; i++)
        lander_tick(&l, false);
    assert(near(l.vy, 0.015f * 50) && near(l.vx, 0.4f) && l.fuel == 1000);
}

static void test_thrust(void)
{
    lander_t l;
    lander_init(&l, 5);
    lander_tick(&l, true);                  // 0.015 down, 0.05 up
    assert(near(l.vy, -0.035f) && l.fuel == 999 && l.thrusting);
    lander_tick(&l, false);
    assert(!l.thrusting && l.fuel == 999);
    lander_init(&l, 5);
    l.fuel = 0;
    lander_tick(&l, true);
    assert(near(l.vy, 0.015f) && l.fuel == 0 && !l.thrusting);   // no fuel, no thrust
    lander_init(&l, 5);                     // tilted thrust pushes sideways
    lander_rotate(&l, 1);
    lander_rotate(&l, 1);                   // 30 degrees
    lander_tick(&l, true);
    assert(near(l.vx, 0.4f + 0.05f * 0.5f));
}

static void test_trig(void)
{
    for (int a = -90; a <= 90; a += 15) {
        assert(fabsf(lander_sin(a) - sinf(a * 3.14159265f / 180)) < 1e-5f);
        assert(fabsf(lander_cos(a) - cosf(a * 3.14159265f / 180)) < 1e-5f);
    }
}

static void test_rotation(void)
{
    lander_t l;
    lander_init(&l, 5);
    lander_rotate(&l, 1);
    assert(l.angle == 15);
    for (int i = 0; i < 10; i++)
        lander_rotate(&l, 1);
    assert(l.angle == 90);
    for (int i = 0; i < 20; i++)
        lander_rotate(&l, -1);
    assert(l.angle == -90);
}

static void test_wrap(void)
{
    lander_t l;
    lander_init(&l, 5);
    l.x = 319.8f;
    l.vx = 0.5f;
    l.y = 10;
    lander_tick(&l, false);
    assert(l.x >= 0 && l.x < 1);
    l.x = 0.2f;
    l.vx = -0.5f;
    lander_tick(&l, false);
    assert(l.x > 319);
    l.y = -50;                              // above the top is allowed
    lander_tick(&l, false);
    assert(l.state == LANDER_FLYING);
}

static void test_engine_off_after_touch(void)
{
    lander_t l;
    lander_init(&l, 9);
    over_pad(&l, 1);
    l.y += 0.45f;                           // the next tick touches, thrusting
    lander_tick(&l, true);
    assert(l.state != LANDER_FLYING);
    assert(!l.thrusting);                   // no flame or drone once down
    lander_tick(&l, true);
    assert(!l.thrusting);
}

static void test_landing(void)
{
    lander_t l;
    lander_init(&l, 9);
    over_pad(&l, 1);
    l.fuel = 640;
    for (int i = 0; i < 100 && l.state == LANDER_FLYING; i++)
        lander_tick(&l, false);
    assert(l.state == LANDER_LANDED);
    assert(l.mult == 5 && l.gain == (50 + 64) * 5 && l.score == l.gain);
    assert(l.ships == 3);                   // a landing costs no ship
    assert(lander_events(&l) == LANDER_EV_LANDED);
    assert(lander_events(&l) == 0);         // reported once
    lander_tick(&l, true);                  // nothing happens after the round
    assert(l.state == LANDER_LANDED);

    long before = l.score;
    lander_next(&l);
    assert(l.state == LANDER_FLYING && l.score == before && l.fuel == 1000);
    over_pad(&l, 0);
    l.fuel = 1000;
    for (int i = 0; i < 100 && l.state == LANDER_FLYING; i++)
        lander_tick(&l, false);
    assert(l.mult == 2 && l.gain == (50 + 100) * 2);

    lander_next(&l);                        // a slight tilt, just under the limits, still lands
    over_pad(&l, 0);
    l.angle = LANDER_MAX_TILT;
    l.vx = LANDER_MAX_VX - 0.05f;
    l.vy = LANDER_MAX_VY - 0.1f;
    for (int i = 0; i < 100 && l.state == LANDER_FLYING; i++)
        lander_tick(&l, false);
    assert(l.state == LANDER_LANDED);
}

static void crash_case(void (*setup)(lander_t *))
{
    lander_t l;
    lander_init(&l, 9);
    over_pad(&l, 1);
    setup(&l);
    for (int i = 0; i < 100 && l.state == LANDER_FLYING; i++)
        lander_tick(&l, false);
    assert(l.state == LANDER_CRASHED);
    assert(l.ships == 2 && l.score == 0 && !l.over);
    assert(lander_events(&l) == LANDER_EV_CRASHED);
}

static void too_fast(lander_t *l) { l->vy = LANDER_MAX_VY + 0.2f; }
static void too_sideways(lander_t *l) { l->vx = LANDER_MAX_VX + 0.1f; }
static void tilted(lander_t *l) { l->angle = LANDER_MAX_TILT + 15; }
static void half_on_pad(lander_t *l) { l->x = 10.0f * l->pad_start[1] - 2; }
static void off_pad(lander_t *l)
{
    l->x = 10.0f * (l->pad_start[1] + l->pad_len[1]) + 40;
    l->y = lander_ground(l, l->x) - 20;
}

static void test_crashes(void)
{
    crash_case(too_fast);
    crash_case(too_sideways);
    crash_case(tilted);
    crash_case(half_on_pad);
    crash_case(off_pad);
}

static void test_game_over(void)
{
    lander_t l;
    lander_init(&l, 3);
    for (int n = 1; n <= 3; n++) {
        l.y = lander_ground(&l, l.x) + 10;  // inside the ground: crashes at once
        l.state = LANDER_FLYING;
        lander_tick(&l, false);
        assert(l.state == LANDER_CRASHED && l.ships == 3 - n);
        unsigned e = lander_events(&l);
        assert((e & LANDER_EV_CRASHED) && !!(e & LANDER_EV_OVER) == (n == 3));
        lander_next(&l);
    }
    assert(l.over && l.ships == 0);
    assert(l.state == LANDER_CRASHED);      // lander_next did nothing
}

static void test_low_fuel(void)
{
    lander_t l;
    lander_init(&l, 5);
    l.fuel = 200;
    l.y = -1000;
    lander_tick(&l, true);                  // 199: crosses 200
    assert(lander_events(&l) == LANDER_EV_LOWFUEL);
    lander_tick(&l, true);
    assert(lander_events(&l) == 0);         // once
}

int main(void)
{
    test_terrain();
    test_start_and_fall();
    test_thrust();
    test_trig();
    test_rotation();
    test_wrap();
    test_engine_off_after_touch();
    test_landing();
    test_crashes();
    test_game_over();
    test_low_fuel();
    puts("test_lander: ok");
    return 0;
}
