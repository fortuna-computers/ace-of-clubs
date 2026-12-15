// Drop's rules (task 9.4e2): pure logic, no game.h. The caller gives the seed,
// calls drop_tick once per fixed step and reads the events the moves report.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define DROP_W 10
#define DROP_H 20

// What happened since the last drop_events call (a bitmask).
#define DROP_EV_MOVED   1       // a piece moved sideways or down by the player
#define DROP_EV_ROTATED 2
#define DROP_EV_LOCKED  4       // a piece locked into the well
#define DROP_EV_CLEARED 8       // rows were cleared: drop_t.cleared says how many
#define DROP_EV_LEVELUP 16
#define DROP_EV_OVER    32      // the next piece overlapped at once

typedef struct {
    uint8_t cells[DROP_H][DROP_W];  // 0 empty, else piece kind + 1
    int kind, rot, x, y;            // the falling piece; x, y: top left of its 4x4 box
    int next;                       // kind of the piece after it
    uint8_t bag[7];
    int bag_pos;
    uint32_t rng;
    long score;
    int lines, level;
    int steps;                      // fixed steps since the piece last fell
    bool over;
    unsigned events;
    int cleared;                    // rows cleared by the last lock
} drop_t;

void drop_init(drop_t *d, uint32_t seed);
// The 4x4 shape of a piece kind (0-6: I O T S Z J L) in rotation 0-3: bit 15 - (4 * row + col).
uint16_t drop_shape(int kind, int rot);
// Moves the piece sideways; false (nothing happens) at a wall or a locked cell.
bool drop_move(drop_t *d, int dx);
// Rotates clockwise; if it overlaps, tries one cell left, then one right.
bool drop_rotate(drop_t *d);
// Moves down 1 and scores 1; false when it can't (it does not lock).
bool drop_soft(drop_t *d);
// Falls to the bottom (2 points per row) and locks.
void drop_hard(drop_t *d);
// One fixed step: the piece falls once every drop_period steps and locks when it can't.
void drop_tick(drop_t *d);
// Steps per fall at the current level: 48, minus 4 per level, at least 4.
int drop_period(const drop_t *d);
// The events since the last call; clears them.
unsigned drop_events(drop_t *d);
