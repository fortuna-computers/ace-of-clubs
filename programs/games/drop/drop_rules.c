// Drop's rules (task 9.4e2). See drop_rules.h.
#include "drop_rules.h"

#include <string.h>

// Rotation 0 of I O T S Z J L, as four rows of four characters.
static const char *const base[7][4] = {
    { "....", "####", "....", "...." },
    { ".##.", ".##.", "....", "...." },
    { ".#..", "###.", "....", "...." },
    { ".##.", "##..", "....", "...." },
    { "##..", ".##.", "....", "...." },
    { "#...", "###.", "....", "...." },
    { "..#.", "###.", "....", "...." },
};

static uint16_t shapes[7][4];
static bool shapes_ready;

// Clockwise: cell (r, c) goes to (c, 3 - r).
static uint16_t rotate_mask(uint16_t m)
{
    uint16_t out = 0;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            if (m & (1u << (15 - (4 * r + c))))
                out |= 1u << (15 - (4 * c + (3 - r)));
    return out;
}

static void build_shapes(void)
{
    if (shapes_ready)
        return;
    for (int k = 0; k < 7; k++) {
        uint16_t m = 0;
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++)
                if (base[k][r][c] == '#')
                    m |= 1u << (15 - (4 * r + c));
        for (int rot = 0; rot < 4; rot++) {
            shapes[k][rot] = m;
            m = rotate_mask(m);
        }
    }
    shapes_ready = true;
}

uint16_t drop_shape(int kind, int rot)
{
    build_shapes();
    return shapes[kind][rot & 3];
}

static uint32_t next_rand(drop_t *d)
{
    uint32_t x = d->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return d->rng = x;
}

// The next kind from the shuffled bag of 7.
static int draw_kind(drop_t *d)
{
    if (d->bag_pos >= 7) {
        for (int i = 0; i < 7; i++)
            d->bag[i] = (uint8_t)i;
        for (int i = 6; i > 0; i--) {
            int j = (int)(next_rand(d) % (uint32_t)(i + 1));
            uint8_t t = d->bag[i];
            d->bag[i] = d->bag[j];
            d->bag[j] = t;
        }
        d->bag_pos = 0;
    }
    return d->bag[d->bag_pos++];
}

// Does the piece (kind, rot) with its box at (x, y) overlap a wall, the floor or a locked cell?
static bool collides(const drop_t *d, int kind, int rot, int x, int y)
{
    uint16_t m = drop_shape(kind, rot);
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            if (!(m & (1u << (15 - (4 * r + c)))))
                continue;
            int cx = x + c, cy = y + r;
            if (cx < 0 || cx >= DROP_W || cy >= DROP_H)
                return true;
            if (cy >= 0 && d->cells[cy][cx])
                return true;
        }
    return false;
}

static void spawn(drop_t *d)
{
    d->kind = d->next;
    d->next = draw_kind(d);
    d->rot = 0;
    d->x = 3;
    d->y = 0;
    d->steps = 0;
    if (collides(d, d->kind, 0, d->x, d->y)) {
        d->over = true;
        d->events |= DROP_EV_OVER;
    }
}

void drop_init(drop_t *d, uint32_t seed)
{
    memset(d, 0, sizeof *d);
    d->rng = seed ? seed : 0x9e3779b9u;
    d->bag_pos = 7;
    d->level = 1;
    d->next = draw_kind(d);
    spawn(d);
    d->events = 0;
}

int drop_period(const drop_t *d)
{
    int g = 48 - 4 * (d->level - 1);
    return g < 4 ? 4 : g;
}

unsigned drop_events(drop_t *d)
{
    unsigned e = d->events;
    d->events = 0;
    return e;
}

bool drop_move(drop_t *d, int dx)
{
    if (d->over || collides(d, d->kind, d->rot, d->x + dx, d->y))
        return false;
    d->x += dx;
    d->events |= DROP_EV_MOVED;
    return true;
}

bool drop_rotate(drop_t *d)
{
    if (d->over)
        return false;
    int rot = (d->rot + 1) & 3;
    static const int kicks[3] = { 0, -1, 1 };
    for (int i = 0; i < 3; i++) {
        if (!collides(d, d->kind, rot, d->x + kicks[i], d->y)) {
            d->rot = rot;
            d->x += kicks[i];
            d->events |= DROP_EV_ROTATED;
            return true;
        }
    }
    return false;
}

bool drop_soft(drop_t *d)
{
    if (d->over || collides(d, d->kind, d->rot, d->x, d->y + 1))
        return false;
    d->y++;
    d->score++;
    d->events |= DROP_EV_MOVED;
    return true;
}

static void lock_piece(drop_t *d)
{
    uint16_t m = drop_shape(d->kind, d->rot);
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            if ((m & (1u << (15 - (4 * r + c)))) && d->y + r >= 0)
                d->cells[d->y + r][d->x + c] = (uint8_t)(d->kind + 1);
    d->events |= DROP_EV_LOCKED;

    int n = 0;
    for (int r = DROP_H - 1; r >= 0;) {
        bool full = true;
        for (int c = 0; c < DROP_W; c++)
            if (!d->cells[r][c])
                full = false;
        if (!full) {
            r--;
            continue;
        }
        memmove(d->cells[1], d->cells[0], (size_t)r * DROP_W);
        memset(d->cells[0], 0, DROP_W);
        n++;                    // the same row index now holds the one above: look again
    }
    d->cleared = n;
    if (n) {
        static const int points[5] = { 0, 100, 300, 500, 800 };
        d->score += (long)points[n] * d->level;
        d->lines += n;
        d->events |= DROP_EV_CLEARED;
        int level = 1 + d->lines / 10;
        if (level > d->level) {
            d->level = level;
            d->events |= DROP_EV_LEVELUP;
        }
    }
    spawn(d);
}

void drop_hard(drop_t *d)
{
    if (d->over)
        return;
    while (!collides(d, d->kind, d->rot, d->x, d->y + 1)) {
        d->y++;
        d->score += 2;
    }
    lock_piece(d);
}

void drop_tick(drop_t *d)
{
    if (d->over)
        return;
    if (++d->steps < drop_period(d))
        return;
    d->steps = 0;
    if (collides(d, d->kind, d->rot, d->x, d->y + 1))
        lock_piece(d);
    else
        d->y++;
}
