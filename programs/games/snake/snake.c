// snake: the classic game (task 9.4e1) in a 320x240 window. Rules in
// snake_rules.c; this file draws, reads keys and plays sounds.
//
//   snake
//
// Arrows steer, P pauses, M mutes, F2 starts a new game, Esc quits. Needs the
// window manager.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <game.h>

#include "../common/keys.h"
#include "../common/pixmap.h"
#include "../common/scores.h"
#include "../common/sound.h"
#include "snake_rules.h"

#define CELL 16
#define GRID_Y 16               // the status line is above

// Colors are the card's palette (0 black, 2 dark green, 4 green, 6 lime, 8 red, 15 white).
// Heading right; the other directions are rotations (clockwise, as RIGHT, DOWN, LEFT, UP).
static const char *const head_rows[16] = {
    "................",
    "................",
    "...66666666.....",
    "..66666666666...",
    ".6666666666666..",
    ".666666660f666..",
    ".666666660f6666.",
    ".66666666666666.",
    ".66666666666666.",
    ".666666660f6666.",
    ".666666660f666..",
    ".6666666666666..",
    "..66666666666...",
    "...66666666.....",
    "................",
    "................",
};
static const char *const body_rows[16] = {
    "................",
    "................",
    "..222222222222..",
    ".22222222222222.",
    ".22222444422222.",
    ".22224444442222.",
    ".22224444442222.",
    ".22224444442222.",
    ".22224444442222.",
    ".22224444442222.",
    ".22224444442222.",
    ".22222444422222.",
    ".22222222222222.",
    "..222222222222..",
    "................",
    "................",
};
static const char *const apple_rows[16] = {
    "................",
    "..........2.....",
    ".........22.....",
    "....88..22..88..",
    "...888822.8888..",
    "..888888888888..",
    "..88d888888888..",
    "..88d8888888888.",
    "..888888888888..",
    "..888888888888..",
    "..888888888888..",
    "...8888888888...",
    "....88888888....",
    ".....888888.....",
    "................",
    "................",
};

// An original two-voice tune (A minor, 8 bars of 4/4), square lead over a triangle bass.
static const char tune_play[] =
    "t150 v60 o5 l8 "
    "a c e c a4 e4 | g b >d <b g4 d4 | f a >c <a f4 c4 | e g+ b g+ e2 | "
    "e a >c <a e4 c4 | d g b g d4 g4 | c e g e f4 e4 | d e f+ g+ a2;"
    "w2 v90 o3 l4 "
    "a e a e | g d g d | f c f c | e b e b | a e a e | g d g d | c g f c | e b e e";
static const char tune_win[] = "t180 v70 o5 c8 e8 g8 >c4 r8 <g8 >c2";

static const game_sfx sfx_eat = { .wave = ACE_SYNTH_SQUARE, .level = 60, .hz = 520, .hz_end = 1040, .ms = 50 };
static const game_sfx sfx_die = { .wave = ACE_SYNTH_TRIANGLE, .level = 80, .hz = 400, .hz_end = 80, .ms = 600 };

typedef struct {
    snake s;
    int head_img, body_img, apple_img;
    int steps;                  // fixed steps since the last tick
    bool paused;
    snake_result end;           // SNAKE_DIED or SNAKE_WON once over
    bool new_best;
    long best;
} game_state;

static void new_game(game_state *g)
{
    snake_init(&g->s, game_ticks() * 2654435761u + 12345);
    g->steps = 0;
    g->paused = false;
    g->end = SNAKE_MOVED;
    g->new_best = false;
    g->best = scores_get("snake");
    snd_pause(false);
    snd_tune(tune_play);
}

static void set_paused(game_state *g, bool p)
{
    g->paused = p;
    snd_pause(p);
}

static void finish(game_state *g, snake_result r)
{
    g->end = r;
    if (r == SNAKE_DIED) {
        snd_stop_tune();
        snd_sfx(&sfx_die);
    } else {
        snd_tune_once(tune_win);
    }
    if (scores_put("snake", g->s.length, false) == 1)
        g->new_best = true;
    if (g->s.length > g->best)
        g->best = g->s.length;
}

static void update(void *user)
{
    game_state *g = user;
    if (g->paused || g->end != SNAKE_MOVED)
        return;
    if (++g->steps < snake_period(&g->s))
        return;
    g->steps = 0;
    snake_result r = snake_tick(&g->s);
    if (r == SNAKE_ATE)
        snd_sfx(&sfx_eat);
    else if (r == SNAKE_DIED || r == SNAKE_WON)
        finish(g, r);
}

static void centered(int y, uint8_t color, const char *s)
{
    game_text((GAME_W - (int)strlen(s) * 7) / 2, y, 0, color, GAME_TRANSPARENT, s);
}

static void draw(void *user)
{
    game_state *g = user;
    game_clear(0);
    game_rect(0, 0, GAME_W, GRID_Y, 1, true);
    char line[48];
    long len = g->s.length;
    snprintf(line, sizeof line, "Length %ld  Best %ld", len, g->best > len ? g->best : len);
    game_text(4, 1, 0, 15, GAME_TRANSPARENT, line);
    const char *note = g->paused ? "Paused" : snd_muted() ? "Muted" : "";
    game_text(GAME_W - 4 - (int)strlen(note) * 7, 1, 0, 14, GAME_TRANSPARENT, note);

    game_image(g->s.apple.x * CELL, GRID_Y + g->s.apple.y * CELL, g->apple_img);
    for (int i = g->s.length - 1; i >= 1; i--) {
        snake_cell c = snake_at(&g->s, i);
        game_image(c.x * CELL, GRID_Y + c.y * CELL, g->body_img);
    }
    static const unsigned rot[4] = { 0, GAME_ROT_90, GAME_ROT_180, GAME_ROT_270 };
    snake_cell h = snake_at(&g->s, 0);
    game_image_ex(h.x * CELL, GRID_Y + h.y * CELL, g->head_img, 0, 0, 0, 0, rot[g->s.dir]);

    if (g->end == SNAKE_DIED || g->end == SNAKE_WON) {
        game_rect(40, 92, 240, 56, 0, true);
        game_rect(40, 92, 240, 56, 15, false);
        centered(100, 15, g->end == SNAKE_WON ? "You filled the board!" : "Game over");
        centered(116, g->new_best ? 14 : 5, g->new_best ? "New best!" : "");
        centered(130, 5, "F2 to play again");
    }
}

static void event(const game_event *ev, void *user)
{
    game_state *g = user;
    if (ev->type == GAME_EV_QUIT) {
        game_quit();
    } else if (ev->type == GAME_EV_FOCUS && !ev->focus) {
        set_paused(g, true);
    } else if (ev->type == GAME_EV_KEY_DOWN) {
        switch (ev->key) {
        case GAME_KEY_ESCAPE: game_quit(); break;
        case GAME_KEY_RIGHT: snake_turn(&g->s, SNAKE_RIGHT); break;
        case GAME_KEY_DOWN: snake_turn(&g->s, SNAKE_DOWN); break;
        case GAME_KEY_LEFT: snake_turn(&g->s, SNAKE_LEFT); break;
        case GAME_KEY_UP: snake_turn(&g->s, SNAKE_UP); break;
        case KEY_P:
            if (g->end == SNAKE_MOVED)
                set_paused(g, !g->paused);
            break;
        case KEY_M: snd_toggle_mute(); break;
        case KEY_F2: new_game(g); break;
        default: break;
        }
    }
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: snake\n");
        return 2;
    }
    if (game_open("Snake", 0) < 0) {
        fprintf(stderr, "snake: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    static game_state g;
    g.head_img = pixmap_load(head_rows, 16);
    g.body_img = pixmap_load(body_rows, 16);
    g.apple_img = pixmap_load(apple_rows, 16);
    if (g.head_img < 0 || g.body_img < 0 || g.apple_img < 0) {
        fprintf(stderr, "snake: the sprites: %s\n", strerror(errno));
        game_close();
        return 1;
    }
    new_game(&g);
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, &g);
    if (r < 0)
        fprintf(stderr, "snake: game_run: %s\n", strerror(errno));
    game_close();
    return r < 0 ? 1 : 0;
}
