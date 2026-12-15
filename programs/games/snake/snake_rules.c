#include "snake_rules.h"

#include <string.h>

static uint32_t next_random(snake *s)
{
    uint32_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return x;
}

snake_cell snake_at(const snake *s, int i)
{
    return s->body[(s->head - i + SNAKE_CELLS) % SNAKE_CELLS];
}

// An apple on a random free cell (the snake is shorter than the board).
static void place_apple(snake *s)
{
    int free_cells = SNAKE_CELLS - s->length;
    int pick = (int)(next_random(s) % (uint32_t)free_cells);
    for (int y = 0; y < SNAKE_H; y++) {
        for (int x = 0; x < SNAKE_W; x++) {
            if (s->occupied[y][x])
                continue;
            if (pick-- == 0) {
                s->apple = (snake_cell){ (uint8_t)x, (uint8_t)y };
                return;
            }
        }
    }
}

void snake_init(snake *s, uint32_t seed)
{
    memset(s, 0, sizeof *s);
    s->rng = seed ? seed : 1;       // xorshift needs a non-zero state
    s->length = 3;
    s->dir = SNAKE_RIGHT;
    for (int i = 0; i < 3; i++) {
        s->body[i] = (snake_cell){ (uint8_t)(SNAKE_W / 2 - 2 + i), SNAKE_H / 2 };
        s->occupied[SNAKE_H / 2][SNAKE_W / 2 - 2 + i] = 1;
    }
    s->head = 2;
    place_apple(s);
}

void snake_turn(snake *s, snake_dir d)
{
    snake_dir last = s->nqueued > 0 ? s->queued[s->nqueued - 1] : s->dir;
    if (s->over || s->nqueued == 2 || d == last || d == (snake_dir)((last + 2) % 4))
        return;
    s->queued[s->nqueued++] = d;
}

int snake_period(const snake *s)
{
    int p = 8 - s->apples / 5;
    return p < 3 ? 3 : p;
}

snake_result snake_tick(snake *s)
{
    if (s->over)
        return s->length == SNAKE_CELLS ? SNAKE_WON : SNAKE_DIED;
    if (s->nqueued > 0) {
        s->dir = s->queued[0];
        s->queued[0] = s->queued[1];
        s->nqueued--;
    }
    static const int dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
    snake_cell h = snake_at(s, 0);
    int nx = h.x + dx[s->dir], ny = h.y + dy[s->dir];
    if (nx < 0 || nx >= SNAKE_W || ny < 0 || ny >= SNAKE_H) {
        s->over = true;
        return SNAKE_DIED;
    }
    bool eating = nx == s->apple.x && ny == s->apple.y;
    snake_cell tail = snake_at(s, s->length - 1);
    // The tail leaves its cell this tick unless the snake grows.
    if (!eating)
        s->occupied[tail.y][tail.x] = 0;
    if (s->occupied[ny][nx]) {
        s->over = true;
        return SNAKE_DIED;
    }
    s->head = (s->head + 1) % SNAKE_CELLS;
    s->body[s->head] = (snake_cell){ (uint8_t)nx, (uint8_t)ny };
    s->occupied[ny][nx] = 1;
    if (!eating)
        return SNAKE_MOVED;
    s->length++;
    s->apples++;
    if (s->length == SNAKE_CELLS) {
        s->over = true;
        return SNAKE_WON;
    }
    place_apple(s);
    return SNAKE_ATE;
}
