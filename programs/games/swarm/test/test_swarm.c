// Host tests of Swarm's rules (task 9.4e4): swarm_rules.c.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../swarm_rules.h"

static void fresh(swarm_t *s)
{
    swarm_init(s, 5);
    swarm_events(s);
}

static void ticks(swarm_t *s, int n)
{
    for (int i = 0; i < n; i++)
        swarm_tick(s, 0, false);
}

// Nothing can shoot or dive: for tests of one thing at a time.
static void quiet(swarm_t *s)
{
    s->fire_timer = s->dive_timer = 1 << 30;
}

static void test_formation(void)
{
    swarm_t s;
    fresh(&s);
    quiet(&s);
    assert(s.form_y == 30 && s.dir == 1);
    int y0 = s.form_y, x0 = s.form_x;
    ticks(&s, 4);
    assert(s.form_x == x0 + 1);             // 1 px every 4 steps
    int guard = 0;
    while (s.dir == 1 && guard++ < 5000)
        ticks(&s, 1);
    assert(s.dir == -1 && s.form_y == y0 + 6);
    assert(s.form_x + 7 * SW_PITCH_X + SW_AW >= SW_W);
    guard = 0;
    while (s.dir == -1 && guard++ < 5000)
        ticks(&s, 1);
    assert(s.dir == 1 && s.form_y == y0 + 12 && s.form_x <= 0);
}

static void test_speed_and_beat(void)
{
    swarm_t s;
    fresh(&s);
    assert(swarm_speed(&s) == 4);
    s.killed = 8;
    assert(swarm_speed(&s) == 3);
    s.killed = 24;
    assert(swarm_speed(&s) == 1);
    s.killed = 31;
    assert(swarm_speed(&s) == 1);
    // The beat's rate follows the speed.
    for (int speed = 4; speed >= 1; speed--) {
        fresh(&s);
        quiet(&s);
        s.killed = (4 - speed) * 8;
        int beats = 0;
        for (int i = 0; i < 320; i++) {
            swarm_tick(&s, 0, false);
            if (swarm_events(&s) & SW_EV_STEP)
                beats++;
        }
        assert(beats == 320 / (speed * SW_BEAT_MOVES));
    }
}

static void test_player_shot(void)
{
    swarm_t s;
    fresh(&s);
    quiet(&s);
    swarm_tick(&s, 0, true);
    assert(swarm_events(&s) & SW_EV_SHOT);
    int y = s.shot_y;
    swarm_tick(&s, 0, true);                // held fire: no second shot
    assert(!(swarm_events(&s) & SW_EV_SHOT) && s.shot_y == y - 4);

    // Shots score by row: aim at the alien in column 3 of each row.
    int want[4] = { 30, 20, 20, 10 };
    for (int r = 3; r >= 0; r--) {
        fresh(&s);
        quiet(&s);
        s.killed = -1000;                   // the formation hardly moves
        for (int rr = 0; rr < 4; rr++)
            for (int c = 0; c < 8; c++)
                s.alive[rr][c] = (rr <= r && c == 3) || (rr == 0 && c == 7);
        for (int rr = 0; rr < r; rr++)
            s.alive[rr][3] = false;
        s.px = swarm_slot(&s, r, 3).x + 8 - SW_PW / 2;
        long before = s.score;
        for (int i = 0; i < 100 && s.alive[r][3]; i++)
            swarm_tick(&s, 0, true);
        assert(!s.alive[r][3]);
        assert(s.score - before == want[r]);
        assert(swarm_events(&s) & SW_EV_ALIEN_HIT);
        assert(s.hit_kind == swarm_kind(r));
        assert(!s.shot_on);
    }
}

static void test_diver(void)
{
    swarm_t s;
    fresh(&s);
    s.fire_timer = 1 << 30;
    s.dive_timer = 1;
    swarm_tick(&s, 0, false);
    assert(swarm_events(&s) & SW_EV_DIVE_START);
    assert(s.dv.active && s.dv.row == 3);
    int r = s.dv.row, c = s.dv.col;

    // The same seed gives the same dive and shots.
    swarm_t a, b;
    fresh(&a);
    fresh(&b);
    for (int i = 0; i < 600; i++) {
        swarm_tick(&a, 0, false);
        swarm_tick(&b, 0, false);
        assert(a.dv.x == b.dv.x && a.dv.y == b.dv.y && a.n_eshots == b.n_eshots);
        if (a.over)
            break;
    }

    // A diver shot down is worth double (a middle row: 2 * 20).
    swarm_t d;
    fresh(&d);
    quiet(&d);
    memset(d.alive, 0, sizeof d.alive);     // only a middle alien and one far away
    d.alive[1][3] = true;
    d.alive[0][7] = true;
    d.killed = -1000;
    d.dive_timer = 1;
    d.px = 100;
    for (int i = 0; i < 40 && !d.dv.active; i++) {
        d.dive_timer = 1;
        swarm_tick(&d, 0, false);
    }
    d.dive_timer = 1 << 30;
    assert(d.dv.active);
    while (d.dv.row != 1) {                 // the other one dived: let it go
        d.dv.active = false;
        d.dive_timer = 1;
        swarm_tick(&d, 0, false);
        d.dive_timer = 1 << 30;
    }
    {
        long before = d.score;
        d.shot_on = true;
        d.shot_x = d.dv.x + 6;
        d.shot_y = d.dv.y + 4 + 4;
        swarm_tick(&d, 0, false);
        assert(d.score - before == 40);
        assert(!d.dv.active);
    }

    // A diver leaving the bottom comes back from the top into its slot.
    swarm_t e;
    fresh(&e);
    quiet(&e);
    e.dive_timer = 1;
    e.px = 0;
    swarm_tick(&e, 0, false);
    assert(e.dv.active);
    r = e.dv.row;
    c = e.dv.col;
    e.dive_timer = 1 << 30;
    swarm_events(&e);
    int guard = 0;
    while (!e.dv.returning && guard++ < 1000) {
        e.invul = 100;                      // not killed by the player on the way
        swarm_tick(&e, 0, false);
    }
    assert(e.dv.returning && (swarm_events(&e) & SW_EV_DIVE_END));
    assert(e.alive[r][c]);
    guard = 0;
    while (e.dv.active && guard++ < 1000)
        swarm_tick(&e, 0, false);
    assert(!e.dv.active && e.alive[r][c]);
}

static void test_enemy_shots(void)
{
    swarm_t s;
    fresh(&s);
    s.px = 0;
    for (int i = 0; i < 3000 && !s.over; i++) {
        s.fire_timer = 1;                   // a shot at every step
        s.invul = 100;                      // the player cannot die
        swarm_tick(&s, 0, false);
        assert(s.n_eshots <= SW_MAX_ESHOTS);
        s.form_y = 30;
    }
}

static void test_player_hit(void)
{
    swarm_t s;
    fresh(&s);
    quiet(&s);
    s.eshot[0] = (sw_pt){ s.px + 4, SW_PY - 2 };
    s.eshot[1] = (sw_pt){ 0, 100 };
    s.n_eshots = 2;
    swarm_tick(&s, 0, false);
    assert(s.lives == 2 && (swarm_events(&s) & SW_EV_PLAYER_HIT));
    assert(s.n_eshots == 0 && s.invul > 0);
    // No second hit during the 1 s.
    s.eshot[0] = (sw_pt){ s.px + 4, SW_PY - 2 };
    s.n_eshots = 1;
    swarm_tick(&s, 0, false);
    assert(s.lives == 2);
    ticks(&s, 70);
    s.eshot[0] = (sw_pt){ s.px + 4, SW_PY - 2 };
    s.n_eshots = 1;
    swarm_tick(&s, 0, false);
    assert(s.lives == 1);
}

static void test_game_over(void)
{
    swarm_t s;
    fresh(&s);
    quiet(&s);
    s.lives = 1;
    s.eshot[0] = (sw_pt){ s.px + 4, SW_PY - 2 };
    s.n_eshots = 1;
    swarm_tick(&s, 0, false);
    assert(s.over && s.lives == 0 && (swarm_events(&s) & SW_EV_OVER));

    fresh(&s);
    quiet(&s);
    s.form_y = SW_LOSE_Y - 3 * SW_PITCH_Y - SW_AH - 1;
    swarm_tick(&s, 0, false);
    assert(!s.over);
    s.form_y++;
    swarm_tick(&s, 0, false);
    assert(s.over);
}

static void test_waves_and_extra(void)
{
    swarm_t s;
    fresh(&s);
    quiet(&s);
    memset(s.alive, 0, sizeof s.alive);
    swarm_tick(&s, 0, false);
    assert(s.wave == 2 && s.form_y == 36 && (swarm_events(&s) & SW_EV_WAVE));
    assert(s.alive[0][0] && s.alive[3][7] && s.killed == 0);
    for (int w = 3; w <= 9; w++) {
        quiet(&s);
        memset(s.alive, 0, sizeof s.alive);
        swarm_tick(&s, 0, false);
        assert(s.wave == w);
    }
    assert(s.form_y == 60);                 // at most 30 px lower

    fresh(&s);
    quiet(&s);
    s.score = 4980;
    s.killed = -1000;
    s.alive[3][3] = true;
    s.px = swarm_slot(&s, 3, 3).x + 8 - SW_PW / 2;
    for (int i = 0; i < 100 && s.alive[3][3]; i++)
        swarm_tick(&s, 0, true);
    assert(s.score == 4990 && s.lives == 3);
    s.alive[0][3] = true;                   // 30 more: 5020
    s.shot_on = false;
    s.score = 4990;
    s.alive[0][3] = true;
    s.alive[1][3] = s.alive[2][3] = s.alive[3][3] = false;
    s.px = swarm_slot(&s, 0, 3).x + 8 - SW_PW / 2;
    for (int i = 0; i < 100 && s.alive[0][3]; i++)
        swarm_tick(&s, 0, true);
    assert(s.score == 5020 && s.lives == 4 && (swarm_events(&s) & SW_EV_EXTRA));
}

int main(void)
{
    test_formation();
    test_speed_and_beat();
    test_player_shot();
    test_diver();
    test_enemy_shots();
    test_player_hit();
    test_game_over();
    test_waves_and_extra();
    puts("test_swarm: ok");
    return 0;
}
