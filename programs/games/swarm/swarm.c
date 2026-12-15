// swarm: an alien shooter (task 9.4e4) in a 320x240 window. Rules in
// swarm_rules.c; this file draws, reads keys and plays sounds.
//
//   swarm
//
// Left/Right move, Space fires, P pauses, M mutes, F2 starts a new game, Esc
// quits. Needs the window manager.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <game.h>

#include "../common/keys.h"
#include "../common/pixmap.h"
#include "../common/scores.h"
#include "../common/sound.h"
#include "swarm_rules.h"

// Our own sprites ('.' transparent; digits and a-f are the card's palette).
static const char *const alien0[2][12] = {      // top row: magenta
    { "....99....99....", ".....9....9.....", "....99999999....", "...9999999999...",
      "..999099999909..", "..999999999999..", "..9.99999999.9..", "..9.9......9.9..",
      "....99....99....", "...99......99...", "................", "................" },
    { "....99....99....", "..9..9....9..9..", "..9.99999999.9..", "..999999999999..",
      "..999099999909..", "...9999999999...", "....99999999....", ".....99..99.....",
      "....99....99....", ".....9....9.....", "................", "................" },
};
static const char *const alien1[2][12] = {      // middle rows: cyan
    { "................", "......7777......", "....77777777....", "...7777777777...",
      "..77077777707...", "..777777777777..", "....77.77.77....", "...77.7777.77...",
      "..77........77..", "................", "................", "................" },
    { "................", "......7777......", "....77777777....", "...7777777777...",
      "..77077777707...", "..777777777777..", "....77.77.77....", "....7.7777.7....",
      "...7..7..7..7...", "................", "................", "................" },
};
static const char *const alien2[2][12] = {      // bottom row: yellow
    { "................", "....eeeeeeee....", "..eeeeeeeeeeee..", ".eeeeeeeeeeeeee.",
      ".ee0eeeeee0eeee.", ".eeeeeeeeeeeeee.", "..ee..eeee..ee..", "...e.e....e.e...",
      "..ee........ee..", "................", "................", "................" },
    { "................", "....eeeeeeee....", "..eeeeeeeeeeee..", ".eeeeeeeeeeeeee.",
      ".ee0eeeeee0eeee.", ".eeeeeeeeeeeeee.", "..ee..eeee..ee..", "..e..e....e..e..",
      "...ee......ee...", "................", "................", "................" },
};
static const char *const ship_art[10] = {
    ".......ff.......", "......f44f......", "......4444......", "....44444444....",
    "..4444444444444.", ".444444444444444", ".444444444444444", ".446644444466444",
    ".44..........44.", "................",
};
static const char *const boom_art[12] = {
    "..c....f...c....", "...c...f..c.....", "....c.cfc.c.....", "c....cfffc....c.",
    ".ccc.cfffc.ccc..", "..cccfffffccc...", "ffffffffffffffff", "..cccfffffccc...",
    ".ccc.cfffc.ccc..", "c....cfffc....c.", "....c.cfc.c.....", "...c...f..c.....",
};

// Beat: 4 bass pitches, cycled.
static const uint16_t beat_hz[4] = { 98, 87, 78, 73 };

static const game_sfx sfx_shot = { .wave = ACE_SYNTH_SQUARE, .level = 30, .hz = 1400, .hz_end = 300, .ms = 100 };
static const game_sfx sfx_alien[3] = {
    { .wave = ACE_SYNTH_NOISE, .level = 45, .hz = 2400, .ms = 90 },
    { .wave = ACE_SYNTH_NOISE, .level = 45, .hz = 1800, .ms = 90 },
    { .wave = ACE_SYNTH_NOISE, .level = 45, .hz = 1200, .ms = 90 },
};
static const game_sfx sfx_player_hit = { .wave = ACE_SYNTH_NOISE, .level = 70, .hz = 3000, .hz_end = 60, .ms = 700 };
static const game_sfx sfx_whine = { .wave = ACE_SYNTH_TRIANGLE, .level = 35, .hz = 400, .hz_end = 1600, .ms = 0 };

typedef struct {
    swarm_t w;
    int alien[3][2], ship, boom;
    bool paused, new_best;
    long best;
    int beat;                   // index into beat_hz
    int whine_h;                // handle of the held diver whine, or -1
    int whine_t;                // steps of whine, for its rising pitch
    uint32_t seed_n;
} game_state;

static void stop_whine(game_state *g)
{
    if (g->whine_h >= 0)
        game_sfx_stop(g->whine_h);
    g->whine_h = -1;
}

static void new_game(game_state *g)
{
    stop_whine(g);
    swarm_init(&g->w, game_ticks() * 2654435761u + 12345 + ++g->seed_n);
    g->paused = false;
    g->new_best = false;
    g->best = scores_get("swarm");
    g->beat = 0;
    snd_pause(false);
}

static void set_paused(game_state *g, bool p)
{
    g->paused = p;
    if (p)
        stop_whine(g);
    snd_pause(p);
}

static void handle_events(game_state *g)
{
    unsigned e = swarm_events(&g->w);
    if (e & SW_EV_SHOT)
        snd_sfx(&sfx_shot);
    if (e & SW_EV_ALIEN_HIT)
        snd_sfx(&sfx_alien[g->w.hit_kind]);
    if (e & SW_EV_DIVE_START) {
        stop_whine(g);
        if (!snd_muted() && !g->paused) {
            game_sfx s = sfx_whine;
            g->whine_h = game_sfx_play(&s);     // -1 (no slot, no audio): silent
            g->whine_t = 0;
        }
    }
    if (e & SW_EV_DIVE_END)
        stop_whine(g);
    if (e & SW_EV_STEP) {
        game_sfx s = { .wave = ACE_SYNTH_SQUARE, .level = 40, .hz = beat_hz[g->beat], .ms = 60 };
        g->beat = (g->beat + 1) % 4;
        snd_sfx(&s);
    }
    if (e & SW_EV_PLAYER_HIT)
        snd_sfx(&sfx_player_hit);
    if (e & SW_EV_EXTRA)
        snd_tune_once("t160 v50 o5 l16 c e g >c4");
    if (e & SW_EV_WAVE)
        snd_tune_once("t160 v40 o4 l16 g >c e g4");
    if (e & SW_EV_OVER) {
        stop_whine(g);
        snd_sfx(&sfx_player_hit);
        if (scores_put("swarm", g->w.score, false) == 1)
            g->new_best = true;
        if (g->w.score > g->best)
            g->best = g->w.score;
    }
}

static void update(void *user)
{
    game_state *g = user;
    if (g->paused || g->w.over)
        return;
    bool l = game_key_down(GAME_KEY_LEFT), r = game_key_down(GAME_KEY_RIGHT);
    swarm_tick(&g->w, l && !r ? -1 : r && !l ? 1 : 0, game_key_down(GAME_KEY_SPACE));
    if (g->whine_h >= 0 && g->w.dv.active) {
        g->whine_t++;
        game_sfx_set(g->whine_h, 400 + g->whine_t * 8, 35);
    }
    handle_events(g);
}

static const int star_xy[][2] = {
    { 12, 40 }, { 40, 120 }, { 70, 70 }, { 95, 190 }, { 130, 30 }, { 150, 150 }, { 180, 100 },
    { 205, 210 }, { 230, 60 }, { 255, 170 }, { 280, 20 }, { 300, 130 }, { 20, 200 }, { 310, 90 },
};

static void draw(void *user)
{
    game_state *g = user;
    const swarm_t *w = &g->w;
    game_clear(0);
    for (int i = 0; i < (int)(sizeof star_xy / sizeof star_xy[0]); i++)
        game_pixel(star_xy[i][0], star_xy[i][1], 5);

    char line[48];
    snprintf(line, sizeof line, "Score %ld", w->score);
    game_text(4, 4, 0, 15, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "Best %ld", g->best > w->score ? g->best : w->score);
    game_text(100, 4, 0, 14, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "Lives %d", w->lives);
    game_text(190, 4, 0, 15, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "Wave %d", w->wave);
    game_text(260, 4, 0, 15, GAME_TRANSPARENT, line);

    int frame = (w->moves / 4) & 1;
    for (int r = 0; r < SW_ROWS; r++)
        for (int c = 0; c < SW_COLS; c++) {
            if (!w->alive[r][c] || (w->dv.active && w->dv.row == r && w->dv.col == c))
                continue;
            sw_pt p = swarm_slot(w, r, c);
            game_image(p.x, p.y, g->alien[swarm_kind(r)][frame]);
        }
    if (w->dv.active)
        game_image(w->dv.x, w->dv.y, g->alien[swarm_kind(w->dv.row)][(w->dv.t / 6) & 1]);

    if (w->shot_on)
        game_rect(w->shot_x, w->shot_y, 2, 6, 15, true);
    for (int i = 0; i < w->n_eshots; i++)
        game_rect(w->eshot[i].x, w->eshot[i].y, 2, 6, 8, true);
    for (int i = 0; i < SW_MAX_EXPL; i++)
        if (w->expl[i].t > 0)
            game_image(w->expl[i].x, w->expl[i].y, g->boom);
    // The ship blinks while invulnerable.
    if (!w->over && (w->invul == 0 || (w->invul / 4) % 2 == 0))
        game_image(w->px, SW_PY, g->ship);

    const char *note = g->paused ? "Paused" : snd_muted() ? "Muted" : "";
    game_text(4, 228, 0, 14, GAME_TRANSPARENT, note);
    game_text(150, 228, 0, 5, GAME_TRANSPARENT, "Arrows move  Space fire  P M F2 Esc");

    if (w->over) {
        game_rect(90, 90, 140, 62, 0, true);
        game_rect(90, 90, 140, 62, 15, false);
        game_text(90 + (140 - 9 * 7) / 2, 98, 0, 15, GAME_TRANSPARENT, "Game over");
        if (g->new_best)
            game_text(90 + (140 - 9 * 7) / 2, 114, 0, 14, GAME_TRANSPARENT, "New best!");
        game_text(90 + (140 - 8 * 7) / 2, 134, 0, 5, GAME_TRANSPARENT, "F2: again");
    }
}

static void event(const game_event *ev, void *user)
{
    game_state *g = user;
    if (ev->type == GAME_EV_QUIT) {
        game_quit();
    } else if (ev->type == GAME_EV_FOCUS && !ev->focus) {
        if (!g->w.over)
            set_paused(g, true);
    } else if (ev->type == GAME_EV_KEY_DOWN) {
        switch (ev->key) {
        case GAME_KEY_ESCAPE: game_quit(); break;
        case KEY_P:
            if (!g->w.over)
                set_paused(g, !g->paused);
            break;
        case KEY_M:
            snd_toggle_mute();
            if (snd_muted())
                stop_whine(g);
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
        fprintf(stderr, "usage: swarm\n");
        return 2;
    }
    if (game_open("Swarm", 0) < 0) {
        fprintf(stderr, "swarm: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    static game_state g;
    g.whine_h = -1;
    bool ok = true;
    for (int k = 0; k < 3; k++) {
        const char *const (*art)[12] = k == 0 ? alien0 : k == 1 ? alien1 : alien2;
        for (int f = 0; f < 2; f++) {
            g.alien[k][f] = pixmap_load(art[f], 12);
            ok = ok && g.alien[k][f] >= 0;
        }
    }
    g.ship = pixmap_load(ship_art, 10);
    g.boom = pixmap_load(boom_art, 12);
    if (!ok || g.ship < 0 || g.boom < 0) {
        fprintf(stderr, "swarm: the sprites: %s\n", strerror(errno));
        game_close();
        return 1;
    }
    new_game(&g);
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, &g);
    if (r < 0)
        fprintf(stderr, "swarm: game_run: %s\n", strerror(errno));
    game_close();
    return r < 0 ? 1 : 0;
}
