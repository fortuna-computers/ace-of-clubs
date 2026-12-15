// Host tests of Snake's rules (task 9.4e1): snake_rules.c.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../snake_rules.h"

static void ticks(snake *s, int n)
{
    while (n-- > 0)
        snake_tick(s);
}

static snake_cell head(const snake *s) { return snake_at(s, 0); }

// A snake on row 7 heading right with the apple put where the test wants it.
static void fresh(snake *s)
{
    snake_init(s, 1);
    s->apple = (snake_cell){ 0, 0 };
}

static void test_start(void)
{
    snake a, b, c;
    snake_init(&a, 42);
    snake_init(&b, 42);
    snake_init(&c, 43);
    assert(a.apple.x == b.apple.x && a.apple.y == b.apple.y);   // same seed, same apple
    assert(a.length == 3 && head(&a).x == 10 && head(&a).y == 7 && a.dir == SNAKE_RIGHT);
    assert(!a.occupied[a.apple.y][a.apple.x]);
    (void)c;
    snake_init(&a, 0);                  // seed 0 still works
    assert(a.rng != 0);
}

static void test_move_and_turns(void)
{
    snake s;
    fresh(&s);
    ticks(&s, 3);
    assert(head(&s).x == 13 && head(&s).y == 7 && s.length == 3);
    snake_turn(&s, SNAKE_LEFT);         // reversal: ignored
    snake_tick(&s);
    assert(head(&s).x == 14 && head(&s).y == 7);
    snake_turn(&s, SNAKE_RIGHT);        // the same direction: ignored, no slot used
    assert(s.nqueued == 0);
    snake_turn(&s, SNAKE_DOWN);
    snake_turn(&s, SNAKE_LEFT);         // two in one tick: both queued...
    snake_turn(&s, SNAKE_UP);           // ...a third is dropped
    assert(s.nqueued == 2);
    snake_tick(&s);
    assert(head(&s).x == 14 && head(&s).y == 8);
    snake_tick(&s);
    assert(head(&s).x == 13 && head(&s).y == 8);
    snake_tick(&s);                     // nothing queued: goes on left
    assert(head(&s).x == 12 && head(&s).y == 8);
    snake_turn(&s, SNAKE_UP);           // a turn against the queued direction is judged
    snake_turn(&s, SNAKE_DOWN);         // against it, not the current one: reversal of up
    assert(s.nqueued == 1);
}

static void test_eat(void)
{
    snake s;
    fresh(&s);
    s.apple = (snake_cell){ 12, 7 };
    assert(snake_tick(&s) == SNAKE_MOVED);
    assert(snake_tick(&s) == SNAKE_ATE);
    assert(s.length == 4 && s.apples == 1);
    assert(s.occupied[7][12] && s.occupied[7][9]);
    assert(!s.occupied[s.apple.y][s.apple.x]);
    snake_tick(&s);
    assert(s.length == 4);
}

static void test_wall(void)
{
    snake s;
    fresh(&s);
    for (int i = 0; i < 9; i++)
        assert(snake_tick(&s) == SNAKE_MOVED);
    assert(head(&s).x == 19);
    assert(snake_tick(&s) == SNAKE_DIED && s.over);
    assert(snake_tick(&s) == SNAKE_DIED);       // stays dead
    snake_turn(&s, SNAKE_UP);
    assert(s.nqueued == 0);
}

static void test_body(void)
{
    snake s;
    fresh(&s);
    // Grow to length 5 and curl into itself: right, down, left, up.
    s.apple = (snake_cell){ 11, 7 };
    assert(snake_tick(&s) == SNAKE_ATE);
    s.apple = (snake_cell){ 12, 7 };
    assert(snake_tick(&s) == SNAKE_ATE);
    s.apple = (snake_cell){ 0, 0 };
    snake_turn(&s, SNAKE_DOWN);
    snake_tick(&s);
    snake_turn(&s, SNAKE_LEFT);
    snake_tick(&s);
    snake_turn(&s, SNAKE_UP);
    assert(snake_tick(&s) == SNAKE_DIED);       // up into its own body
}

static void test_tail_cell(void)
{
    snake s;
    fresh(&s);
    // Length 4 curled into a square: the head moves into the cell the tail leaves.
    s.apple = (snake_cell){ 11, 7 };
    snake_tick(&s);
    s.apple = (snake_cell){ 0, 0 };
    snake_turn(&s, SNAKE_DOWN);
    snake_tick(&s);                             // body (11,8)(11,7)(10,7)(9,7)
    snake_turn(&s, SNAKE_LEFT);
    snake_tick(&s);                             // (10,8)(11,8)(11,7)(10,7)
    snake_turn(&s, SNAKE_UP);
    // Now the tail is (10,7) and the head's next cell is (10,7): the tail
    // leaves it this tick, so it is free.
    assert(snake_at(&s, 3).x == 10 && snake_at(&s, 3).y == 7);
    assert(snake_tick(&s) == SNAKE_MOVED);
}

static void test_period(void)
{
    snake s;
    fresh(&s);
    assert(snake_period(&s) == 8);
    s.apples = 4;
    assert(snake_period(&s) == 8);
    s.apples = 5;
    assert(snake_period(&s) == 7);
    s.apples = 25;
    assert(snake_period(&s) == 3);
    s.apples = 100;
    assert(snake_period(&s) == 3);
}

static void test_apples_free(void)
{
    snake s;
    // Eat along a serpentine path: after each apple, check where the next one
    // was put, then move it onto the path so the snake keeps eating.
    snake_init(&s, 99);
    int eaten = 0;
    snake_dir horiz = SNAKE_RIGHT;
    while (!s.over && head(&s).y < SNAKE_H - 1) {
        snake_cell h = head(&s);
        int nx = h.x + (horiz == SNAKE_RIGHT ? 1 : -1);
        snake_cell next;
        if (nx < 0 || nx >= SNAKE_W) {
            snake_turn(&s, SNAKE_DOWN);
            next = (snake_cell){ h.x, (uint8_t)(h.y + 1) };
            horiz = horiz == SNAKE_RIGHT ? SNAKE_LEFT : SNAKE_RIGHT;
        } else {
            snake_turn(&s, horiz);
            next = (snake_cell){ (uint8_t)nx, h.y };
        }
        if (s.occupied[next.y][next.x])
            break;
        s.apple = next;
        assert(snake_tick(&s) == SNAKE_ATE);
        eaten++;
        assert(!s.occupied[s.apple.y][s.apple.x]);   // the new apple is on a free cell
        if (s.dir == SNAKE_DOWN)
            snake_turn(&s, horiz);
    }
    assert(eaten >= 30);
}

static void test_win(void)
{
    snake s;
    // One cell short of a full board: the head is next to the last free cell, which holds the apple.
    memset(&s, 0, sizeof s);
    s.rng = 1;
    s.dir = SNAKE_RIGHT;
    s.length = SNAKE_CELLS - 1;
    // Fill the board in a boustrophedon path ending at (0,13)... the head must
    // be adjacent to the free cell: row by row, the head at the end of the path.
    int n = 0;
    snake_cell path[SNAKE_CELLS];
    for (int y = 0; y < SNAKE_H; y++) {
        for (int i = 0; i < SNAKE_W; i++)
            path[n++] = (snake_cell){ (uint8_t)(y % 2 == 0 ? i : SNAKE_W - 1 - i), (uint8_t)y };
    }
    // path[0] is the tail ... path[CELLS-2] is the head; path[CELLS-1] is free (the apple).
    for (int i = 0; i < SNAKE_CELLS - 1; i++) {
        s.body[i] = path[i];                        // path[0] is the tail
        s.occupied[path[i].y][path[i].x] = 1;
    }
    // Rows are 14 (even): the path ends at (0,13) going left. Free cell is the last one.
    s.head = SNAKE_CELLS - 2;
    snake_cell last = path[SNAKE_CELLS - 1];
    snake_cell h = head(&s);
    assert(last.x == 0 && last.y == 13 && h.x == 1 && h.y == 13);
    s.dir = SNAKE_LEFT;
    s.apple = last;
    assert(snake_tick(&s) == SNAKE_WON && s.over && s.length == SNAKE_CELLS);
    assert(snake_tick(&s) == SNAKE_WON);
}

int main(void)
{
    test_start();
    test_move_and_turns();
    test_eat();
    test_wall();
    test_body();
    test_tail_cell();
    test_period();
    test_apples_free();
    test_win();
    puts("test_snake: ok");
    return 0;
}
