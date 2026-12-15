// Swarm's rules (task 9.4e4): pure logic, no game.h. One swarm_tick is one
// fixed step of 1/60 s. The caller gives the seed and the player's input and
// reads the events each tick reports. Integer pixels, screen 320x240.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SW_W 320
#define SW_H 240
#define SW_ROWS 4
#define SW_COLS 8
#define SW_AW 16                // alien size
#define SW_AH 12
#define SW_PITCH_X 24           // spacing of the formation's slots
#define SW_PITCH_Y 18
#define SW_PW 16                // player size
#define SW_PH 10
#define SW_PY 220
#define SW_MAX_ESHOTS 3
#define SW_MAX_EXPL 8
#define SW_LOSE_Y 205           // the formation's lowest alien bottom reaching this ends the game
#define SW_BEAT_MOVES 8         // one SW_EV_STEP per this many sideways moves

// What happened since the last swarm_events call (a bitmask).
#define SW_EV_SHOT       1      // the player fired
#define SW_EV_ALIEN_HIT  2      // an alien died: swarm_t.hit_kind says which kind (0-2)
#define SW_EV_DIVE_START 4
#define SW_EV_DIVE_END   8      // the diver left the bottom or died
#define SW_EV_PLAYER_HIT 16
#define SW_EV_STEP       32     // the formation's beat (every SW_BEAT_MOVES sideways moves)
#define SW_EV_WAVE       64     // a new wave started
#define SW_EV_EXTRA      128    // extra life
#define SW_EV_OVER       256

typedef struct { int x, y, t; } sw_expl;    // t: steps left
typedef struct { int x, y; } sw_pt;

typedef struct {
    bool alive[SW_ROWS][SW_COLS];
    int form_x, form_y;         // top left of slot (0, 0)
    int dir;                    // 1 right, -1 left
    int fcount;                 // steps since the last sideways move
    int moves;                  // sideways moves made (for the animation frame and the beat)
    int killed;                 // aliens killed in this wave

    struct {
        bool active;
        int row, col;           // its slot
        bool returning;         // coming back from the top to its slot
        int t, n;               // steps since it left; steps the dive lasts
        int x0, tx;             // x at the start and the player's x it aims at
        int x, y;
        bool fired;
    } dv;
    int dive_timer, fire_timer;

    int px;                     // player's x (left edge)
    bool shot_on;
    int shot_x, shot_y;
    sw_pt eshot[SW_MAX_ESHOTS];
    int n_eshots;
    int invul;                  // steps of invulnerability left
    sw_expl expl[SW_MAX_EXPL];

    long score;
    int lives, wave;
    bool extra_given;
    bool over;
    int hit_kind;
    unsigned events;
    uint32_t rng;
} swarm_t;

void swarm_init(swarm_t *s, uint32_t seed);
// One fixed step. move: -1, 0 or 1 (held); fire: the fire key is down.
void swarm_tick(swarm_t *s, int move, bool fire);
// The events since the last call; clears them.
unsigned swarm_events(swarm_t *s);
// Steps between sideways moves now: 4, less 1 per 8 kills in the wave, at least 1.
int swarm_speed(const swarm_t *s);
// The alien kind of a row (0 top, 1 middle, 2 bottom) and its points (30/20/10).
int swarm_kind(int row);
int swarm_points(int kind);
// Where the slot (row, col) is now.
sw_pt swarm_slot(const swarm_t *s, int row, int col);
