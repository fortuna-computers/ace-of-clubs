// solitaire: Klondike (task 9.4e5b) in a 320x240 window. The rules are in
// klondike.c, the table's geometry in sol_layout.c; this file draws, maps the
// mouse and keys, and plays the sounds.
//
//   solitaire [-3] [-s seed]
//
// Drag a card (and the ones on it) to move it, double-click to send it to a
// foundation, click the stock to draw. Ctrl+Z undoes, F2 deals a new game,
// M mutes, Esc quits. Needs the window manager.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <game.h>

#include "../common/keys.h"
#include "../common/pixmap.h"
#include "../common/scores.h"
#include "../common/sound.h"
#include "klondike.h"
#include "sol_layout.h"

// Colors are the card's palette (0 black, 1 blue, 2 dark green, 3 light blue,
// 4 green, 5 gray-blue hint text, 8 red, 14 yellow, 15 white).
#define C_BLACK 0
#define C_BLUE 1
#define C_TABLE 2
#define C_LIGHTBLUE 3
#define C_SLOT 4
#define C_HINT 5
#define C_RED 8
#define C_NEW 14
#define C_WHITE 15

#define DOUBLE_CLICK_MS 400
#define DRAG_PX 3
#define AUTO_EVERY 6            // updates between the auto-complete's cards

static const char *const heart_s[7] = {
    ".88.88.", "8888888", "8888888", "8888888", ".88888.", "..888..", "...8..." };
static const char *const diamond_s[7] = {
    "...8...", "..888..", ".88888.", "8888888", ".88888.", "..888..", "...8..." };
static const char *const spade_s[7] = {
    "...0...", "..000..", ".00000.", "0000000", "0000000", "...0...", "..000.." };
static const char *const club_s[7] = {
    "..000..", ".00000.", "..000..", "0000000", "0.000.0", "...0...", "..000.." };

static const char *const heart_l[11] = {
    ".888...888.", "88888.88888", "88888888888", "88888888888", "88888888888", ".888888888.",
    "..8888888..", "...88888...", "....888....", ".....8.....", "..........." };
static const char *const diamond_l[11] = {
    ".....8.....", "....888....", "...88888...", "..8888888..", ".888888888.", "88888888888",
    ".888888888.", "..8888888..", "...88888...", "....888....", ".....8....." };
static const char *const spade_l[11] = {
    ".....0.....", "....000....", "...00000...", "..0000000..", ".000000000.", "00000000000",
    "00000000000", "00000000000", ".000.0.000.", ".....0.....", "....000...." };
static const char *const club_l[11] = {
    "....000....", "...00000...", "...00000...", ".00.000.00.", "0000.0.0000", "00000000000",
    "0000.0.0000", ".00..0..00.", ".....0.....", "....000....", "..........." };

// Suits in klondike.h's order: clubs, diamonds, hearts, spades.
static const char *const *const small_art[4] = { club_s, diamond_s, heart_s, spade_s };
static const char *const *const large_art[4] = { club_l, diamond_l, heart_l, spade_l };

static const game_sfx sfx_place = { .wave = ACE_SYNTH_NOISE, .level = 40, .hz = 1800, .ms = 30 };
static const game_sfx sfx_back = { .wave = ACE_SYNTH_NOISE, .level = 18, .hz = 900, .ms = 30 };
static const game_sfx sfx_found = { .wave = ACE_SYNTH_TRIANGLE, .level = 25, .hz = 600, .hz_end = 1200, .ms = 70 };
static const char win_tune[] = "t150 v55 o4 l8 c e g >c <g >c4 e g >e2";

typedef struct {
    klondike *k;
    int draw;
    int suit_s[4], suit_l[4], back;

    // The clock: it runs from the first move, and only while the window has focus.
    bool running, focused;
    long elapsed_ms;
    uint32_t last_tick;

    bool won, new_best;
    long best;                  // fastest win in seconds, 0 none
    bool auto_on;
    int auto_wait;

    // The mouse: a press on a card, maybe becoming a drag.
    bool pressed, dragging;
    sl_hit src;                 // where the press was
    int n;                      // cards picked
    int press_x, press_y;       // where it started
    int grab_x, grab_y;         // pointer offset inside the picked card
    int mx, my;
    // The last click on a card, for the double click.
    sl_hit last_hit;
    uint32_t last_click;
} game_state;

static kl_pile pile_of(sl_hit h) { return (kl_pile){ (enum kl_pile_kind)h.kind, h.index }; }

static void sync(const game_state *g, sl_state *s)
{
    memset(s, 0, sizeof *s);
    s->draw = g->draw;
    s->stock = kl_count(g->k, (kl_pile){ KL_STOCK, 0 });
    s->waste = kl_count(g->k, (kl_pile){ KL_WASTE, 0 });
    for (int f = 0; f < 4; f++)
        s->found[f] = kl_count(g->k, (kl_pile){ KL_FOUND, f });
    for (int c = 0; c < 7; c++) {
        kl_pile p = { KL_TABLEAU, c };
        int n = kl_count(g->k, p);
        for (int i = 0; i < n; i++) {
            if (KL_UP(kl_card_at(g->k, p, i)))
                s->up[c]++;
            else
                s->down[c]++;
        }
    }
}

static void new_game(game_state *g, uint32_t seed)
{
    kl_deal(g->k, seed);
    g->running = g->won = g->new_best = g->auto_on = false;
    g->elapsed_ms = 0;
    g->pressed = g->dragging = false;
    g->last_hit = (sl_hit){ SL_NONE, 0, -1 };
    g->best = scores_get("solitaire");
}

static uint32_t fresh_seed(void)
{
    return (uint32_t)time(NULL) * 2654435761u ^ (game_ticks() * 40503u);
}

// ---- Input ----

static void finish_if_won(game_state *g)
{
    if (g->won || !kl_won(g->k))
        return;
    g->won = true;
    g->running = false;
    g->auto_on = false;
    long secs = g->elapsed_ms / 1000;
    if (scores_put("solitaire", secs ? secs : 1, true) == 1)
        g->new_best = true;
    if (g->best == 0 || secs < g->best)
        g->best = secs ? secs : 1;
    snd_tune_once(win_tune);
}

// A move the player made: the clock starts, sounds, maybe the win or the auto-complete.
static void moved(game_state *g, const game_sfx *sfx)
{
    g->running = true;
    snd_sfx(sfx);
    finish_if_won(g);
    if (!g->won && kl_can_autocomplete(g->k)) {
        g->auto_on = true;
        g->auto_wait = AUTO_EVERY;
    }
}

// Cards i..top of a tableau column move together only as a run: alternating
// colors, descending ranks.
static bool run_ok(const klondike *k, kl_pile p, int i)
{
    int n = kl_count(k, p);
    for (int j = i; j + 1 < n; j++) {
        kl_card a = kl_card_at(k, p, j), b = kl_card_at(k, p, j + 1);
        if (KL_RED(a) == KL_RED(b) || KL_RANK(a) != KL_RANK(b) + 1)
            return false;
    }
    return true;
}

static void press(game_state *g, int x, int y)
{
    if (g->won || g->auto_on)
        return;
    sl_state s;
    sync(g, &s);
    sl_hit h = sl_hit_test(&s, x, y);
    g->pressed = true;
    g->dragging = false;
    g->src = h;
    g->n = 0;
    g->press_x = x;
    g->press_y = y;
    g->mx = x;
    g->my = y;
    sl_rect r = { 0 };
    switch (h.kind) {
    case SL_WASTE:
        g->n = 1;
        r = sl_waste_rect(&s, h.card);
        break;
    case SL_FOUND:
        if (h.card >= 0) {
            g->n = 1;
            r = sl_found_rect(h.index);
        }
        break;
    case SL_TABLEAU:
        if (h.card >= s.down[h.index] && run_ok(g->k, pile_of(h), h.card)) {
            g->n = s.down[h.index] + s.up[h.index] - h.card;
            r = sl_tab_rect(&s, h.index, h.card);
        }
        break;
    default:
        break;
    }
    g->grab_x = x - r.x;
    g->grab_y = y - r.y;
}

static void click(game_state *g, uint32_t now)
{
    sl_hit h = g->src;
    if (h.kind == SL_STOCK) {
        if (kl_draw(g->k))
            moved(g, &sfx_place);
        return;
    }
    if (g->n == 0)
        return;
    bool same = h.kind == g->last_hit.kind && h.index == g->last_hit.index && h.card == g->last_hit.card;
    if (same && now - g->last_click < DOUBLE_CLICK_MS) {
        g->last_hit = (sl_hit){ SL_NONE, 0, -1 };
        // Only a pile's top card goes (the engine refuses the rest).
        if (h.kind != SL_FOUND && g->n == 1 && kl_to_foundation(g->k, pile_of(h)))
            moved(g, &sfx_found);
        return;
    }
    g->last_hit = h;
    g->last_click = now;
}

static void release(game_state *g, int x, int y)
{
    if (!g->pressed)
        return;
    g->pressed = false;
    if (!g->dragging) {
        click(g, game_ticks());
        return;
    }
    g->dragging = false;
    sl_state s;
    sync(g, &s);
    sl_hit t = sl_drop_target(&s, x - g->grab_x, y - g->grab_y, g->src.kind, g->src.index);
    if (t.kind == SL_NONE)
        return;                         // dropped on nothing: the cards go back
    if (kl_move(g->k, pile_of(g->src), g->n, pile_of(t)))
        moved(g, t.kind == SL_FOUND ? &sfx_found : &sfx_place);
    else
        snd_sfx(&sfx_back);
}

static void motion(game_state *g, int x, int y)
{
    g->mx = x;
    g->my = y;
    if (g->pressed && !g->dragging && g->n > 0) {
        int dx = x - g->press_x, dy = y - g->press_y;
        if (dx * dx + dy * dy >= DRAG_PX * DRAG_PX)
            g->dragging = true;
    }
}

static void event(const game_event *ev, void *user)
{
    game_state *g = user;
    switch (ev->type) {
    case GAME_EV_QUIT:
        game_quit();
        break;
    case GAME_EV_FOCUS:
        g->focused = ev->focus;
        g->last_tick = game_ticks();
        if (!ev->focus)
            g->pressed = g->dragging = false;
        break;
    case GAME_EV_MOUSE_DOWN:
        if (ev->button == 0)
            press(g, ev->x, ev->y);
        break;
    case GAME_EV_MOUSE_MOVE:
        motion(g, ev->x, ev->y);
        break;
    case GAME_EV_MOUSE_UP:
        if (ev->button == 0) {
            motion(g, ev->x, ev->y);
            release(g, ev->x, ev->y);
        }
        break;
    case GAME_EV_KEY_DOWN:
        if (ev->key == GAME_KEY_ESCAPE) {
            game_quit();
        } else if (ev->key == KEY_M) {
            snd_toggle_mute();
        } else if (ev->key == KEY_F2) {
            new_game(g, fresh_seed());
        } else if (ev->key == KEY_Z && (ev->mods & GAME_MOD_CTRL) && !g->auto_on && !g->dragging) {
            if (kl_undo(g->k)) {
                g->won = false;
                snd_sfx(&sfx_back);
            }
        }
        break;
    default:
        break;
    }
}

static void update(void *user)
{
    game_state *g = user;
    uint32_t now = game_ticks();
    if (g->running && g->focused && !g->won)
        g->elapsed_ms += now - g->last_tick;
    g->last_tick = now;
    if (g->auto_on && --g->auto_wait <= 0) {
        g->auto_wait = AUTO_EVERY;
        if (kl_autostep(g->k))
            moved(g, &sfx_found);
        else
            g->auto_on = false;
    }
}

// ---- Drawing ----

static void draw_back(const game_state *g, int x, int y, int h)
{
    game_image_ex(x, y, g->back, 0, 0, SL_CARD_W, h, 0);
}

static void draw_slot(sl_rect r)
{
    game_rect(r.x, r.y, r.w, r.h, C_SLOT, false);
}

static const char *rank_name(int r)
{
    static const char *const names[] = { "", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };
    return names[r];
}

// A face-up card, h rows of it (a covered card shows only its top strip).
static void draw_face(const game_state *g, int x, int y, kl_card c, int h)
{
    uint8_t ink = KL_RED(c) ? C_RED : C_BLACK;
    int suit = KL_SUIT(c);
    game_rect(x, y, SL_CARD_W, h, C_WHITE, true);
    game_rect(x, y, SL_CARD_W, h, C_BLACK, false);
    game_pixel(x, y, C_TABLE);
    game_pixel(x + SL_CARD_W - 1, y, C_TABLE);
    if (h == SL_CARD_H) {
        game_pixel(x, y + h - 1, C_TABLE);
        game_pixel(x + SL_CARD_W - 1, y + h - 1, C_TABLE);
    }
    game_text(x + 3, y + 2, 4, ink, GAME_TRANSPARENT, rank_name(KL_RANK(c)));
    game_image(x + 20, y + 2, g->suit_s[suit]);
    if (h == SL_CARD_H)
        game_image(x + 12, y + 28, g->suit_l[suit]);
}

static void draw_card(const game_state *g, int x, int y, kl_card c, int h)
{
    if (KL_UP(c))
        draw_face(g, x, y, c, h);
    else
        draw_back(g, x, y, h);
}

static void fmt_time(char *buf, size_t n, long secs)
{
    snprintf(buf, n, "%ld:%02ld", secs / 60, secs % 60);
}

static void centered(int y, uint8_t color, const char *s)
{
    game_text((GAME_W - 7 * (int)strlen(s)) / 2, y, 0, color, GAME_TRANSPARENT, s);
}

static void draw(void *user)
{
    game_state *g = user;
    sl_state s;
    sync(g, &s);
    // While a drag is on, the picked cards are drawn under the pointer and their spot is left empty.
    if (g->dragging) {
        if (g->src.kind == SL_WASTE)
            s.waste--;
        else if (g->src.kind == SL_FOUND)
            s.found[g->src.index]--;
        else
            s.up[g->src.index] -= g->n;
    }

    game_clear(C_TABLE);

    char a[40], b[16], line[96];
    fmt_time(a, sizeof a, g->elapsed_ms / 1000);
    if (g->best)
        fmt_time(b, sizeof b, g->best);
    else
        strcpy(b, "--");
    snprintf(line, sizeof line, "%s  Moves %d  Best %s", a, kl_moves(g->k), b);
    game_text(4, 2, 4, C_WHITE, GAME_TRANSPARENT, line);
    const char *help = snd_muted() ? "Muted  F2 new  Ctrl+Z undo" : "F2 new  Ctrl+Z undo";
    game_text(GAME_W - 6 * (int)strlen(help) - 4, 2, 4, C_HINT, GAME_TRANSPARENT, help);

    // Stock and waste.
    sl_rect r = sl_stock_rect();
    if (s.stock > 0) {
        draw_back(g, r.x, r.y, SL_CARD_H);
    } else {
        draw_slot(r);
        game_circle(r.x + SL_CARD_W / 2, r.y + SL_CARD_H / 2, 8, C_SLOT, false);
    }
    r = sl_waste_rect(&s, 0);
    if (s.waste == 0) {
        draw_slot(r);
    } else {
        int shown = g->draw == 3 ? 3 : 1;
        if (shown > s.waste)
            shown = s.waste;
        for (int i = s.waste - shown; i < s.waste; i++) {
            r = sl_waste_rect(&s, i);
            draw_face(g, r.x, r.y, kl_card_at(g->k, (kl_pile){ KL_WASTE, 0 }, i), SL_CARD_H);
        }
    }
    // Foundations.
    for (int f = 0; f < 4; f++) {
        r = sl_found_rect(f);
        if (s.found[f] == 0) {
            draw_slot(r);
            game_text(r.x + 14, r.y + 20, 0, C_SLOT, GAME_TRANSPARENT, "A");
        } else {
            draw_face(g, r.x, r.y, kl_card_at(g->k, (kl_pile){ KL_FOUND, f }, s.found[f] - 1), SL_CARD_H);
        }
    }
    // Tableau: a covered card shows only its strip, the last one is whole.
    for (int c = 0; c < 7; c++) {
        int n = s.down[c] + s.up[c];
        kl_pile p = { KL_TABLEAU, c };
        if (n == 0) {
            draw_slot(sl_tab_rect(&s, c, 0));
            continue;
        }
        for (int i = 0; i < n; i++) {
            r = sl_tab_rect(&s, c, i);
            int h = SL_CARD_H;
            if (i + 1 < n)
                h = sl_tab_rect(&s, c, i + 1).y - r.y;
            draw_card(g, r.x, r.y, kl_card_at(g->k, p, i), h);
        }
    }

    if (g->dragging) {
        kl_pile p = pile_of(g->src);
        int first = g->src.kind == SL_TABLEAU ? g->src.card : kl_count(g->k, p) - 1;
        int step = SL_UP_STEP;
        int x = g->mx - g->grab_x, y = g->my - g->grab_y;
        for (int i = 0; i < g->n; i++) {
            int h = i + 1 < g->n ? step : SL_CARD_H;
            draw_face(g, x, y + i * step, kl_card_at(g->k, p, first + i), h);
        }
    }

    if (g->won) {
        game_rect(60, 90, 200, 60, C_BLACK, true);
        game_rect(60, 90, 200, 60, C_WHITE, false);
        snprintf(line, sizeof line, "You won in %s", a);
        centered(98, C_WHITE, line);
        if (g->new_best)
            centered(114, C_NEW, "New best!");
        centered(130, C_HINT, "F2: new game");
    }
}

static int usage(void)
{
    fprintf(stderr, "usage: solitaire [-3] [-s seed]\n");
    return 2;
}

int main(int argc, char **argv)
{
    int draw_n = 1;
    bool have_seed = false;
    uint32_t seed = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-3")) {
            draw_n = 3;
        } else if (!strcmp(argv[i], "-s") && i + 1 < argc) {
            char *end;
            unsigned long v = strtoul(argv[++i], &end, 10);
            if (!*argv[i] || *end)
                return usage();
            seed = (uint32_t)v;
            have_seed = true;
        } else {
            return usage();
        }
    }
    game_pointer(true);                 // drags cards: show the pointer in full screen too
    if (game_open("Solitaire", 0) < 0) {
        fprintf(stderr, "solitaire: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    static game_state g;
    g.draw = draw_n;
    g.focused = true;
    bool ok = true;
    for (int s = 0; s < 4; s++) {
        g.suit_s[s] = pixmap_load(small_art[s], 7);
        g.suit_l[s] = pixmap_load(large_art[s], 11);
        ok = ok && g.suit_s[s] >= 0 && g.suit_l[s] >= 0;
    }
    // The card back: blue with a lattice of light blue dots, inside a black outline.
    static char back_rows[SL_CARD_H][SL_CARD_W + 1];
    const char *back_ptr[SL_CARD_H];
    for (int y = 0; y < SL_CARD_H; y++) {
        for (int x = 0; x < SL_CARD_W; x++) {
            char c = '1';
            if (x == 0 || y == 0 || x == SL_CARD_W - 1 || y == SL_CARD_H - 1)
                c = '0';
            else if (x == 1 || y == 1 || x == SL_CARD_W - 2 || y == SL_CARD_H - 2)
                c = 'f';
            else if (x > 3 && y > 3 && x < SL_CARD_W - 4 && y < SL_CARD_H - 4 &&
                     ((x + y) % 6 == 0 || (x - y + 60) % 6 == 0))
                c = '3';
            if ((x == 0 || x == SL_CARD_W - 1) && (y == 0 || y == SL_CARD_H - 1))
                c = '.';
            back_rows[y][x] = c;
        }
        back_rows[y][SL_CARD_W] = 0;
        back_ptr[y] = back_rows[y];
    }
    g.back = pixmap_load(back_ptr, SL_CARD_H);
    g.k = kl_new(have_seed ? seed : fresh_seed(), draw_n);
    if (!ok || g.back < 0 || !g.k) {
        fprintf(stderr, "solitaire: setup: %s\n", strerror(errno));
        kl_free(g.k);
        game_close();
        return 1;
    }
    g.best = scores_get("solitaire");
    g.last_tick = game_ticks();
    g.last_hit = (sl_hit){ SL_NONE, 0, -1 };
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, &g);
    if (r < 0)
        fprintf(stderr, "solitaire: game_run: %s\n", strerror(errno));
    kl_free(g.k);
    game_close();
    return r < 0 ? 1 : 0;
}
