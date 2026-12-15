// Snake's rules (task 9.4e1): pure logic, no game.h. The caller gives the seed
// and calls snake_tick once per step.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SNAKE_W 20
#define SNAKE_H 14
#define SNAKE_CELLS (SNAKE_W * SNAKE_H)

// Clockwise, so the opposite of d is (d + 2) % 4.
typedef enum { SNAKE_RIGHT, SNAKE_DOWN, SNAKE_LEFT, SNAKE_UP } snake_dir;

typedef enum { SNAKE_MOVED, SNAKE_ATE, SNAKE_DIED, SNAKE_WON } snake_result;

typedef struct { uint8_t x, y; } snake_cell;

typedef struct {
    snake_cell body[SNAKE_CELLS];   // ring buffer, newest at head
    uint8_t occupied[SNAKE_H][SNAKE_W];
    int head, length;
    snake_dir dir;                  // the direction of the last move
    snake_dir queued[2];            // turns for the next ticks
    int nqueued;
    snake_cell apple;
    int apples;                     // eaten so far
    uint32_t rng;
    bool over;                      // died or won
} snake;

void snake_init(snake *s, uint32_t seed);
// Queues a turn (at most 2 waiting). Turning back on itself, or to the
// direction it already has, is ignored.
void snake_turn(snake *s, snake_dir d);
// One step. Nothing happens once the game is over (returns the same end).
snake_result snake_tick(snake *s);
// Fixed steps (60 fps) between ticks: 8, minus 1 every 5 apples, at least 3.
int snake_period(const snake *s);
// The i-th cell from the head (0 is the head).
snake_cell snake_at(const snake *s, int i);
