// lander: land a ship on a flat pad (task 9.4e3) in a 320x240 window. Rules in
// lander_rules.c; this file draws, reads keys and plays sounds.
//
//   lander
//
// Up thrusts, Left/Right turn, Space starts the next round, P pauses, M mutes,
// F2 starts a new game, Esc quits. Needs the window manager.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <game.h>

#include "../common/keys.h"
#include "../common/scores.h"
#include "../common/sound.h"
#include "lander_rules.h"

#define DEBRIS_STEPS 60             // a crash's debris lasts one second
#define DEBRIS_LINES 8
#define RAMP_STEPS 30               // steps for the thrust sound to reach full throttle

#define C_GROUND 4
#define C_OUTLINE 6
#define C_PAD 15
#define C_GOOD 4
#define C_BAD 8

static const game_sfx sfx_thrust = { .wave = ACE_SYNTH_NOISE, .level = 30, .hz = 80, .ms = 0 };
static const game_sfx sfx_crash = { .wave = ACE_SYNTH_NOISE, .level = 80, .hz = 900, .hz_end = 50, .ms = 900 };
static const game_sfx sfx_over = { .wave = ACE_SYNTH_TRIANGLE, .level = 80, .hz = 400, .hz_end = 50, .ms = 1200 };
// Landing jingles (original): short on the x2 pad, longer on the x5 pad.
static const char jingle_x2[] = "t160 v60 o5 l16 c e g >c4";
static const char jingle_x5[] = "t160 v60 o5 l16 c e g >c e g >c4 <g >c8 e2";

typedef struct {
    lander_t l;
    bool paused;
    bool new_best;
    long best;
    int thrust_h;               // the held thrust sound's handle, -1 for none
    int ramp;                   // steps of thrust in a row, up to RAMP_STEPS
    int debris;                 // steps of debris left to show
    float crash_x, crash_y;
} game_state;

static void stop_thrust(game_state *g)
{
    if (g->thrust_h >= 0)
        game_sfx_stop(g->thrust_h);
    g->thrust_h = -1;
    g->ramp = 0;
}

static void new_game(game_state *g)
{
    stop_thrust(g);
    lander_init(&g->l, game_ticks() * 2654435761u + 12345);
    g->paused = false;
    g->new_best = false;
    g->best = scores_get("lander");
    g->debris = 0;
    snd_pause(false);
}

static void set_paused(game_state *g, bool p)
{
    g->paused = p;
    if (p)
        stop_thrust(g);
    snd_pause(p);
}

static void handle_events(game_state *g)
{
    unsigned e = lander_events(&g->l);
    if (e & LANDER_EV_LANDED) {
        stop_thrust(g);
        if (!snd_muted())
            snd_tune_once(g->l.mult == 5 ? jingle_x5 : jingle_x2);
    }
    if (e & LANDER_EV_CRASHED) {
        stop_thrust(g);
        g->debris = DEBRIS_STEPS;
        g->crash_x = g->l.x;
        g->crash_y = g->l.y;
        snd_sfx(&sfx_crash);
    }
    if (e & LANDER_EV_LOWFUEL) {
        if (!snd_muted())
            game_beep();
    }
    if (e & LANDER_EV_OVER) {
        snd_sfx(&sfx_over);
        if (scores_put("lander", g->l.score, false) == 1)
            g->new_best = true;
        if (g->l.score > g->best)
            g->best = g->l.score;
    }
}

// Keeps the held thrust sound in step with the thrust: started with it, its
// pitch and level following the throttle, stopped when it ends.
static void update_thrust_sound(game_state *g)
{
    if (!g->l.thrusting || g->paused || snd_muted()) {
        stop_thrust(g);
        return;
    }
    if (g->ramp < RAMP_STEPS)
        g->ramp++;
    uint32_t hz = 80 + 2 * g->ramp;
    int level = 30 + g->ramp;
    if (g->thrust_h < 0) {
        game_sfx s = sfx_thrust;
        s.hz = hz;
        s.level = level;
        g->thrust_h = game_sfx_play(&s);    // -1 (no slot, no audio): silent, retried next step
    } else if (g->ramp < RAMP_STEPS) {
        game_sfx_set(g->thrust_h, hz, level);
    }
}

static void update(void *user)
{
    game_state *g = user;
    if (g->debris > 0)
        g->debris--;
    if (g->paused)
        return;
    lander_tick(&g->l, game_key_down(GAME_KEY_UP));
    handle_events(g);
    update_thrust_sound(g);
}

static void centered(int y, uint8_t color, const char *s)
{
    game_text((LANDER_W - (int)strlen(s) * 7) / 2, y, 0, color, GAME_TRANSPARENT, s);
}

static float absf(float v) { return v < 0 ? -v : v; }

// No libm in programs: round to nearest by hand.
static int iround(float v)
{
    return (int)(v < 0 ? v - 0.5f : v + 0.5f);
}

// Rotates the points (x, y pairs relative to the ship) by the ship's angle.
static void ship_points(const lander_t *l, const int *rel, int n, int *out)
{
    float s = lander_sin(l->angle), c = lander_cos(l->angle);
    for (int i = 0; i < n; i++) {
        out[2 * i] = iround(l->x + rel[2 * i] * c - rel[2 * i + 1] * s);
        out[2 * i + 1] = iround(l->y + rel[2 * i] * s + rel[2 * i + 1] * c);
    }
}

static void draw_terrain(const lander_t *l)
{
    int poly[2 * (LANDER_POINTS + 2)];
    for (int i = 0; i < LANDER_POINTS; i++) {
        poly[2 * i] = 10 * i;
        poly[2 * i + 1] = l->terrain[i];
    }
    poly[2 * LANDER_POINTS] = LANDER_W - 1;
    poly[2 * LANDER_POINTS + 1] = 239;
    poly[2 * LANDER_POINTS + 2] = 0;
    poly[2 * LANDER_POINTS + 3] = 239;
    game_poly(poly, LANDER_POINTS + 2, C_GROUND, true);
    for (int i = 0; i + 1 < LANDER_POINTS; i++)
        game_line(10 * i, l->terrain[i], 10 * i + 10, l->terrain[i + 1], C_OUTLINE);
    static const char *const label[2] = { "x2", "x5" };
    for (int p = 0; p < 2; p++) {
        int x0 = 10 * l->pad_start[p], x1 = x0 + 10 * l->pad_len[p], y = l->terrain[l->pad_start[p]];
        game_line(x0, y, x1, y, C_PAD);
        game_line(x0, y - 1, x1, y - 1, C_PAD);
        game_text((x0 + x1) / 2 - 7, y + 4, 0, C_PAD, GAME_TRANSPARENT, label[p]);
    }
}

static void draw_ship(const game_state *g)
{
    static const int body[10] = { 0, -8, 6, 6, 3, 3, -3, 3, -6, 6 };
    static const int flame[6] = { -3, 4, 3, 4, 0, 12 };
    const lander_t *l = &g->l;
    int pts[10];
    if (l->thrusting) {
        int fl[6], rel[6];
        memcpy(rel, flame, sizeof rel);
        rel[5] = 9 + (int)(game_ticks() / 40 % 4) * 2;     // flickers
        ship_points(l, rel, 3, fl);
        game_poly(fl, 3, 14, true);
    }
    ship_points(l, body, 5, pts);
    game_poly(pts, 5, 15, true);
    game_poly(pts, 5, 7, false);
}

// Debris: lines flying out from where the ship hit, growing for a second.
static void draw_debris(const game_state *g)
{
    static const float dir[DEBRIS_LINES][2] = {
        { 1, 0 }, { 0.7071f, 0.7071f }, { 0, 1 }, { -0.7071f, 0.7071f },
        { -1, 0 }, { -0.7071f, -0.7071f }, { 0, -1 }, { 0.7071f, -0.7071f },
    };
    int t = DEBRIS_STEPS - g->debris;
    for (int i = 0; i < DEBRIS_LINES; i++) {
        float r0 = t * 0.4f, r1 = r0 + 6;
        game_line((int)(g->crash_x + r0 * dir[i][0]), (int)(g->crash_y + r0 * dir[i][1]),
                  (int)(g->crash_x + r1 * dir[i][0]), (int)(g->crash_y + r1 * dir[i][1]), 15);
    }
}

static void draw(void *user)
{
    game_state *g = user;
    const lander_t *l = &g->l;
    game_clear(0);
    draw_terrain(l);
    if (l->state != LANDER_CRASHED)
        draw_ship(g);
    else if (g->debris > 0)
        draw_debris(g);

    char line[64];
    snprintf(line, sizeof line, "Score %ld  Fuel %d  Ships %d  Best %ld", l->score, l->fuel, l->ships,
             g->best > l->score ? g->best : l->score);
    game_text(4, 2, 0, 15, GAME_TRANSPARENT, line);
    bool vx_ok = absf(l->vx) < LANDER_MAX_VX, vy_ok = absf(l->vy) < LANDER_MAX_VY;
    snprintf(line, sizeof line, "vx %5.2f", l->vx);
    game_text(4, 16, 0, vx_ok ? C_GOOD : C_BAD, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "vy %5.2f", l->vy);
    game_text(84, 16, 0, vy_ok ? C_GOOD : C_BAD, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "angle %d", l->angle);
    game_text(164, 16, 0, abs(l->angle) <= LANDER_MAX_TILT ? C_GOOD : C_BAD, GAME_TRANSPARENT, line);
    game_text(250, 16, 0, 14, GAME_TRANSPARENT, g->paused ? "Paused" : snd_muted() ? "Muted" : "");

    if (l->state == LANDER_LANDED) {
        snprintf(line, sizeof line, "Landed! +%ld", l->gain);
        centered(80, 14, line);
        centered(98, 5, "Space: next round");
    } else if (l->state == LANDER_CRASHED) {
        centered(80, 8, "Crashed");
        if (l->over) {
            centered(98, 15, "Game over");
            centered(114, g->new_best ? 14 : 5, g->new_best ? "New best!" : "");
            centered(130, 5, "F2: again");
        } else {
            centered(98, 5, "Space: next round");
        }
    } else if (l->fuel == 0 && l->ships > 0) {
        centered(60, 8, "Out of fuel");
    }
}

static void event(const game_event *ev, void *user)
{
    game_state *g = user;
    if (ev->type == GAME_EV_QUIT) {
        game_quit();
    } else if (ev->type == GAME_EV_FOCUS && !ev->focus) {
        if (!g->paused && g->l.state == LANDER_FLYING)
            set_paused(g, true);
    } else if (ev->type == GAME_EV_KEY_DOWN) {
        bool live = !g->paused && g->l.state == LANDER_FLYING;
        switch (ev->key) {
        case GAME_KEY_ESCAPE: stop_thrust(g); game_quit(); break;
        case GAME_KEY_LEFT: if (live) lander_rotate(&g->l, -1); break;
        case GAME_KEY_RIGHT: if (live) lander_rotate(&g->l, 1); break;
        case GAME_KEY_SPACE:
            if (!g->paused && g->l.state != LANDER_FLYING && !g->l.over) {
                lander_next(&g->l);
                g->debris = 0;
            }
            break;
        case KEY_P:
            if (!g->l.over)
                set_paused(g, !g->paused);
            break;
        case KEY_M:
            snd_toggle_mute();
            stop_thrust(g);         // game_audio_pause released it; update restarts it
            break;
        case KEY_F2: new_game(g); break;
        default: break;
        }
    }
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: lander\n");
        return 2;
    }
    if (game_open("Lander", 0) < 0) {
        fprintf(stderr, "lander: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    static game_state g;
    g.thrust_h = -1;
    new_game(&g);
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, &g);
    if (r < 0)
        fprintf(stderr, "lander: game_run: %s\n", strerror(errno));
    game_close();
    return r < 0 ? 1 : 0;
}
