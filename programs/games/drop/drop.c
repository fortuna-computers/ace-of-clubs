// drop: a falling-blocks puzzle (task 9.4e2) in a 320x240 window. Rules in
// drop_rules.c; this file draws, reads keys and plays sounds.
//
//   drop
//
// Left/Right move, Up rotates, Down soft-drops, Space hard-drops, P pauses,
// M mutes, F2 starts a new game, Esc quits. Needs the window manager.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <game.h>

#include "../common/keys.h"
#include "../common/pixmap.h"
#include "../common/scores.h"
#include "../common/sound.h"
#include "drop_rules.h"

#define CELL 11
#define WELL_X 105
#define WELL_Y 10
#define SIDE_X 232

// Held keys repeat after 12 steps, then every 3 (the card sends no key repeat).
#define REPEAT_FIRST 12
#define REPEAT_EVERY 3

// Fill and lighter edge colors of the 7 kinds (I O T S Z J L), from the card's palette:
// cyan, yellow, magenta, green, red, blue, orange.
static const uint8_t fill_color[7] = { 7, 14, 9, 4, 8, 1, 12 };
static const uint8_t edge_color[7] = { 15, 15, 11, 6, 10, 3, 14 };

// Korobeiniki (a Russian folk song of 1861, public domain), in our own simple
// arrangement in A minor, looping: the A part twice, then the B part. Square
// melody, triangle bass jumping octaves, noise drums. The tempo is put in front
// by start_tune.
static const char tune_body[] =
    "v55 o5 l8 "
    "[e4 <b >c d4 c <b a4 a >c e4 d c <b4. >c d4 e4 c4 <a4 a4 r4 "
    ">d4. f a4 g f e4. c e4 d c <b4 b >c d4 e4 c4 <a4 a4 r4 >]2 "
    "e2 c2 d2 <b2 >c2 <a2 g+2 b4 r4 >e2 c2 d2 <b2 >c4 e4 a2 g+2 r2;"
    "w2 v80 o2 l8 "
    "[[e >e <]4 [a >a <]4 [e >e <]4 [a >a <]4 [d >d <]4 [c >c <]4 [e >e <]4 [a >a <]4]2 "
    "[[a >a <]4 [e >e <]4]4;"
    "w3 v35 o3 l8 "
    "[c r >>c r <<c r >>c r <<]24";

static const game_sfx sfx_move = { .wave = ACE_SYNTH_SQUARE, .level = 15, .hz = 330, .ms = 18 };
static const game_sfx sfx_rotate = { .wave = ACE_SYNTH_SQUARE, .level = 20, .hz = 520, .ms = 25 };
static const game_sfx sfx_lock = { .wave = ACE_SYNTH_TRIANGLE, .level = 70, .hz = 110, .hz_end = 60, .ms = 90 };
static const game_sfx sfx_over = { .wave = ACE_SYNTH_TRIANGLE, .level = 80, .hz = 500, .hz_end = 60, .ms = 900 };
// Rising arpeggio notes for 1-3 lines, played one per step of the clear animation.
static const uint16_t arpeggio_hz[3] = { 523, 659, 784 };

typedef struct {
    drop_t d;
    int img[7];
    bool paused;
    bool new_best;
    long best;
    int hdir, hcount;           // held left/right (-1, 0, 1) and the steps it has been held
    int dcount;                 // steps Down has been held
    int arp_left, arp_total, arp_wait; // the arpeggio still to play after a clear of 1-3 lines
    int tune_level;             // the level the tune was started for
} game_state;

static void start_tune(game_state *g)
{
    char text[sizeof tune_body + 16];
    int bpm = 140 + 10 * (g->d.level - 1);
    if (bpm > 220)
        bpm = 220;
    snprintf(text, sizeof text, "t%d %s", bpm, tune_body);
    g->tune_level = g->d.level;
    snd_tune(text);
}

static void new_game(game_state *g)
{
    drop_init(&g->d, game_ticks() * 2654435761u + 12345);
    g->paused = false;
    g->new_best = false;
    g->best = scores_get("drop");
    g->hdir = g->hcount = g->dcount = 0;
    g->arp_left = g->arp_total = g->arp_wait = 0;
    snd_pause(false);
    start_tune(g);
}

static void set_paused(game_state *g, bool p)
{
    g->paused = p;
    snd_pause(p);
}

static void play_arpeggio_note(game_state *g)
{
    game_sfx s = { .wave = ACE_SYNTH_SQUARE, .level = 45, .ms = 70 };
    s.hz = arpeggio_hz[g->arp_total - g->arp_left];
    snd_sfx(&s);
    g->arp_left--;
    g->arp_wait = 4;
}

// Turns the rules' events into sounds and the score.
static void handle_events(game_state *g)
{
    unsigned e = drop_events(&g->d);
    if (e & DROP_EV_ROTATED)
        snd_sfx(&sfx_rotate);
    if (e & DROP_EV_MOVED)
        snd_sfx(&sfx_move);
    if ((e & DROP_EV_LOCKED) && !(e & DROP_EV_CLEARED))
        snd_sfx(&sfx_lock);
    if (e & DROP_EV_CLEARED) {
        if (g->d.cleared >= 4) {
            static const uint16_t chord[3] = { 262, 330, 392 };
            for (int i = 0; i < 3; i++) {
                game_sfx s = { .wave = ACE_SYNTH_SQUARE, .level = 40, .hz = chord[i], .ms = 350 };
                snd_sfx(&s);
            }
            game_sfx top = { .wave = ACE_SYNTH_TRIANGLE, .level = 50, .hz = 1047, .ms = 350 };
            snd_sfx(&top);
        } else {
            g->arp_left = g->arp_total = g->d.cleared;
            play_arpeggio_note(g);
        }
    }
    if (e & DROP_EV_LEVELUP) {
        static const uint16_t jingle[3] = { 784, 988, 1319 };
        for (int i = 0; i < 3; i++) {
            game_sfx s = { .wave = ACE_SYNTH_SQUARE, .level = 35, .hz = jingle[i], .ms = 120 };
            snd_sfx(&s);
        }
        start_tune(g);
    }
    if (e & DROP_EV_OVER) {
        snd_stop_tune();
        snd_sfx(&sfx_over);
        if (scores_put("drop", g->d.score, false) == 1)
            g->new_best = true;
        if (g->d.score > g->best)
            g->best = g->d.score;
    }
}

static void update(void *user)
{
    game_state *g = user;
    if (g->paused || g->d.over)
        return;

    if (g->arp_left > 0 && --g->arp_wait <= 0)
        play_arpeggio_note(g);

    bool l = game_key_down(GAME_KEY_LEFT), r = game_key_down(GAME_KEY_RIGHT);
    int dir = l && !r ? -1 : r && !l ? 1 : 0;
    if (dir != g->hdir) {
        g->hdir = dir;
        g->hcount = 0;              // the key event already moved the piece
    } else if (dir && ++g->hcount >= REPEAT_FIRST && (g->hcount - REPEAT_FIRST) % REPEAT_EVERY == 0) {
        drop_move(&g->d, dir);
    }

    if (game_key_down(GAME_KEY_DOWN)) {
        if (++g->dcount % REPEAT_EVERY == 0)
            drop_soft(&g->d);
    } else {
        g->dcount = 0;
    }

    drop_tick(&g->d);
    handle_events(g);
}

static void centered(int x, int w, int y, uint8_t color, const char *s)
{
    game_text(x + (w - (int)strlen(s) * 7) / 2, y, 0, color, GAME_TRANSPARENT, s);
}

static void draw_piece(const game_state *g, int kind, int rot, int px, int py)
{
    uint16_t m = drop_shape(kind, rot);
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            if (m & (1u << (15 - (4 * r + c))))
                game_image(px + c * CELL, py + r * CELL, g->img[kind]);
}

static void draw(void *user)
{
    game_state *g = user;
    const drop_t *d = &g->d;
    game_clear(0);

    game_rect(WELL_X - 2, WELL_Y - 2, DROP_W * CELL + 4, DROP_H * CELL + 4, 15, false);
    for (int r = 0; r < DROP_H; r++)
        for (int c = 0; c < DROP_W; c++)
            if (d->cells[r][c])
                game_image(WELL_X + c * CELL, WELL_Y + r * CELL, g->img[d->cells[r][c] - 1]);
    if (!d->over)
        draw_piece(g, d->kind, d->rot, WELL_X + d->x * CELL, WELL_Y + d->y * CELL);

    // The right side: the next piece, then the numbers.
    char line[32];
    game_text(SIDE_X, 10, 0, 14, GAME_TRANSPARENT, "Next");
    draw_piece(g, d->next, 0, SIDE_X, 28);
    snprintf(line, sizeof line, "Score %ld", d->score);
    game_text(SIDE_X, 90, 0, 15, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "Lines %d", d->lines);
    game_text(SIDE_X, 108, 0, 15, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "Level %d", d->level);
    game_text(SIDE_X, 126, 0, 15, GAME_TRANSPARENT, line);
    snprintf(line, sizeof line, "Best %ld", g->best > d->score ? g->best : d->score);
    game_text(SIDE_X, 144, 0, 14, GAME_TRANSPARENT, line);
    const char *note = g->paused ? "Paused" : snd_muted() ? "Muted" : "";
    game_text(SIDE_X, 170, 0, 14, GAME_TRANSPARENT, note);

    // The left side: the keys.
    static const char *const keys[] = {
        "Left Right", "  move", "Up", "  rotate", "Down", "  soft drop", "Space", "  hard drop",
        "P pause", "M mute", "F2 new", "Esc quit",
    };
    for (int i = 0; i < (int)(sizeof keys / sizeof keys[0]); i++)
        game_text(4, 10 + i * 12, 0, i % 2 == 0 && i < 8 ? 15 : 5, GAME_TRANSPARENT, keys[i]);

    if (d->over) {
        int x = WELL_X + 5, w = DROP_W * CELL - 10;
        game_rect(x, 80, w, 62, 0, true);
        game_rect(x, 80, w, 62, 15, false);
        centered(x, w, 88, 15, "Game over");
        centered(x, w, 104, g->new_best ? 14 : 5, g->new_best ? "New best!" : "");
        centered(x, w, 124, 5, "F2: again");
    }
}

static void event(const game_event *ev, void *user)
{
    game_state *g = user;
    if (ev->type == GAME_EV_QUIT) {
        game_quit();
    } else if (ev->type == GAME_EV_FOCUS && !ev->focus) {
        if (!g->d.over)
            set_paused(g, true);
    } else if (ev->type == GAME_EV_KEY_DOWN) {
        bool live = !g->paused && !g->d.over;
        switch (ev->key) {
        case GAME_KEY_ESCAPE: game_quit(); break;
        case GAME_KEY_LEFT: if (live) drop_move(&g->d, -1); break;
        case GAME_KEY_RIGHT: if (live) drop_move(&g->d, 1); break;
        case GAME_KEY_UP: if (live) drop_rotate(&g->d); break;
        case GAME_KEY_DOWN: if (live) { drop_soft(&g->d); g->dcount = 0; } break;
        case GAME_KEY_SPACE: if (live) drop_hard(&g->d); break;
        case KEY_P:
            if (!g->d.over)
                set_paused(g, !g->paused);
            break;
        case KEY_M: snd_toggle_mute(); break;
        case KEY_F2: new_game(g); break;
        default: break;
        }
        handle_events(g);
    }
}

// One 11x11 sprite: the fill with a lighter edge on the top and the left.
static int load_block(uint8_t fill, uint8_t edge)
{
    static const char hex[] = "0123456789abcdef";
    char buf[CELL][CELL + 1];
    const char *rows[CELL];
    for (int r = 0; r < CELL; r++) {
        for (int c = 0; c < CELL; c++)
            buf[r][c] = hex[(r == 0 || c == 0) ? edge : fill];
        buf[r][CELL] = '\0';
        rows[r] = buf[r];
    }
    return pixmap_load(rows, CELL);
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: drop\n");
        return 2;
    }
    if (game_open("Drop", 0) < 0) {
        fprintf(stderr, "drop: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    static game_state g;
    for (int k = 0; k < 7; k++) {
        g.img[k] = load_block(fill_color[k], edge_color[k]);
        if (g.img[k] < 0) {
            fprintf(stderr, "drop: the sprites: %s\n", strerror(errno));
            game_close();
            return 1;
        }
    }
    new_game(&g);
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, &g);
    if (r < 0)
        fprintf(stderr, "drop: game_run: %s\n", strerror(errno));
    game_close();
    return r < 0 ? 1 : 0;
}
