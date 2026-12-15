// Host tests of Drop's rules (task 9.4e2): drop_rules.c.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../drop_rules.h"

enum { I, O, T, S, Z, J, L };

static void fresh(drop_t *d, int kind)
{
    drop_init(d, 7);
    d->kind = kind;
    d->rot = 0;
    d->x = 3;
    d->y = 0;
    drop_events(d);
}

static void fill_row(drop_t *d, int r, int gap_from, int gap_to)
{
    for (int c = 0; c < DROP_W; c++)
        d->cells[r][c] = (c >= gap_from && c < gap_to) ? 0 : 1;
}

static int count(const drop_t *d)
{
    int n = 0;
    for (int r = 0; r < DROP_H; r++)
        for (int c = 0; c < DROP_W; c++)
            n += d->cells[r][c] != 0;
    return n;
}

static void test_pieces(void)
{
    drop_t a, b;
    drop_init(&a, 42);
    drop_init(&b, 42);
    int seen[7] = { 0 };
    for (int i = 0; i < 21; i++) {
        assert(a.kind == b.kind && a.next == b.next);   // same seed, same order
        seen[a.kind]++;
        if (i % 7 == 6) {               // every 7 pieces hold each shape once
            for (int k = 0; k < 7; k++)
                assert(seen[k] == 1);
            memset(seen, 0, sizeof seen);
        }
        memset(a.cells, 0, sizeof a.cells);     // keep the well empty: no game over
        memset(b.cells, 0, sizeof b.cells);
        drop_hard(&a);
        drop_hard(&b);
    }
    drop_t c;
    drop_init(&c, 43);
    drop_init(&a, 42);
    bool differ = false;
    for (int i = 0; i < 14; i++) {
        differ |= a.kind != c.kind;
        memset(a.cells, 0, sizeof a.cells);
        memset(c.cells, 0, sizeof c.cells);
        drop_hard(&a);
        drop_hard(&c);
    }
    assert(differ);
}

static void test_move(void)
{
    drop_t d;
    fresh(&d, O);                       // box x 3: cells at columns 4-5
    for (int i = 0; i < 10; i++)
        drop_move(&d, -1);
    assert(d.x == -1);                  // O's left cell is column 1 of its box
    assert(!drop_move(&d, -1));
    for (int i = 0; i < 20; i++)
        drop_move(&d, 1);
    assert(d.x == 7);
    d.x = 3;
    d.cells[0][3] = 1;                  // a locked cell left of the O (columns 4-5)
    assert(!drop_move(&d, -1));
    assert(drop_move(&d, 1));
    assert(drop_events(&d) == DROP_EV_MOVED);
}

static void test_rotate(void)
{
    drop_t d;
    fresh(&d, T);
    d.y = 5;
    assert(drop_rotate(&d) && d.rot == 1 && d.x == 3);
    assert(drop_events(&d) == DROP_EV_ROTATED);

    // T rot 1 at the left wall (cells in box columns 2-3, board 0-1): rot 2 needs box columns 1-3, so it kicks +1.
    fresh(&d, T);
    d.rot = 1;
    d.x = -2;
    d.y = 5;
    assert(drop_rotate(&d) && d.rot == 2 && d.x == -1);

    // No room either side: nothing happens.
    fresh(&d, T);
    d.rot = 1;
    d.x = -2;
    d.y = 5;
    for (int c = 0; c < DROP_W; c++)
        d.cells[8][c] = 1;              // rot 2 uses box row 3, rot 1 does not
    assert(!drop_rotate(&d) && d.rot == 1 && d.x == -2);
    assert(drop_events(&d) == 0);

    // The I piece at the right wall: horizontal needs 4 columns, so it kicks -1.
    fresh(&d, I);
    d.rot = 1;
    d.x = 7;                            // vertical in box column 2: board column 9
    d.y = 5;
    assert(drop_rotate(&d) && d.rot == 2 && d.x == 6);
}

static void test_gravity(void)
{
    drop_t d;
    fresh(&d, O);
    int g = drop_period(&d);
    assert(g == 48);
    for (int i = 0; i < g - 1; i++)
        drop_tick(&d);
    assert(d.y == 0);
    drop_tick(&d);
    assert(d.y == 1);
    // Falls to the floor: O's cells are in box rows 0-1, so the box stops at y = 18.
    for (int i = 0; i < g * 17; i++)
        drop_tick(&d);
    assert(d.y == 18 && !(d.events & DROP_EV_LOCKED));
    int kind = d.kind;
    for (int i = 0; i < g; i++)
        drop_tick(&d);
    assert(d.events & DROP_EV_LOCKED);
    assert(count(&d) == 4 && d.cells[19][4] == kind + 1);
    assert(d.y == 0);                   // the next piece spawned
}

static void test_clears(void)
{
    static const long points[5] = { 0, 100, 300, 500, 800 };
    for (int level = 1; level <= 2; level++) {
        for (int n = 1; n <= 4; n++) {
            drop_t d;
            fresh(&d, I);
            d.level = level;
            d.rot = 1;                  // vertical: board column x + 2 = 9
            d.x = 7;
            for (int r = 20 - n; r < 20; r++)
                fill_row(&d, r, 9, 10);
            d.cells[19 - n][0] = 5;     // a marker above the full rows: it moves down n rows
            drop_hard(&d);              // the I falls 16 rows: 32 points
            assert(d.cleared == n && d.lines == n);
            assert(d.events & DROP_EV_CLEARED);
            assert(d.score == 32 + points[n] * level);
            assert(d.cells[19][0] == 5);
        }
    }
}

static void test_levels(void)
{
    drop_t d;
    fresh(&d, I);
    d.lines = 9;
    d.rot = 1;
    d.x = 7;
    fill_row(&d, 19, 9, 10);
    drop_hard(&d);
    assert(d.lines == 10 && d.level == 2);
    assert(d.events & DROP_EV_LEVELUP);
    assert(drop_period(&d) == 44);
    d.level = 11;
    assert(drop_period(&d) == 8);
    d.level = 30;
    assert(drop_period(&d) == 4);
}

static void test_soft_hard(void)
{
    drop_t d;
    fresh(&d, O);
    assert(drop_soft(&d) && d.score == 1 && d.y == 1);
    drop_hard(&d);                      // from y 1 to 18: 17 rows
    assert(d.score == 1 + 34);
    d.over = false;
    fresh(&d, O);
    d.y = 18;
    assert(!drop_soft(&d) && d.score == 0);
}

static void test_events(void)
{
    // A lock that also ends the game reports both.
    drop_t d;
    fresh(&d, O);
    for (int r = 2; r < DROP_H; r++)
        for (int c = 1; c < DROP_W; c++)
            d.cells[r][c] = 1;
    for (int i = 0; i < 60; i++)
        drop_tick(&d);
    unsigned e = drop_events(&d);
    assert((e & DROP_EV_LOCKED) && (e & DROP_EV_OVER) && d.over);
    assert(drop_events(&d) == 0);

    // A 4-row clear reports CLEARED once, with 4 rows.
    fresh(&d, I);
    d.rot = 1;
    d.x = 7;
    for (int r = 16; r < 20; r++)
        fill_row(&d, r, 9, 10);
    drop_hard(&d);
    e = drop_events(&d);
    assert((e & DROP_EV_CLEARED) && (e & DROP_EV_LOCKED) && !(e & DROP_EV_OVER) && d.cleared == 4);
}

static void test_over(void)
{
    drop_t d;
    drop_init(&d, 3);
    assert(!d.over);
    for (int c = 0; c < DROP_W; c++)
        d.cells[1][c] = 1;
    d.cells[1][9] = 0;
    for (int i = 0; i < 10 && !d.over; i++)
        drop_hard(&d);
    assert(d.over);
    long s = d.score;
    drop_tick(&d);
    assert(!drop_move(&d, 1) && !drop_rotate(&d) && !drop_soft(&d));
    drop_hard(&d);
    assert(d.score == s);
}

int main(void)
{
    test_pieces();
    test_move();
    test_rotate();
    test_gravity();
    test_clears();
    test_levels();
    test_soft_hard();
    test_events();
    test_over();
    puts("test_drop: ok");
    return 0;
}
