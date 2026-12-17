// Lander's rules (task 9.4e3): pure logic, no game.h, all in floats, one fixed
// step = 1/60 s. The caller gives the seed, calls lander_tick once per step and
// reads the events. The tests may set the state directly.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define LANDER_W 320                // the field; terrain points every 10 pixels
#define LANDER_POINTS 33
#define LANDER_YMIN 120
#define LANDER_YMAX 230
#define LANDER_SHIPS 3
#define LANDER_FUEL 1000
#define LANDER_LOW_FUEL 200         // the low-fuel event fires when fuel falls below this
#define LANDER_MAX_VY 1.0f          // landing limits: |vy| and |vx| under these (pixels per step),
#define LANDER_MAX_VX 0.5f          // |angle| at most LANDER_MAX_TILT degrees
#define LANDER_MAX_TILT 15

// What happened since the last lander_events call (a bitmask).
#define LANDER_EV_LANDED   1        // lander_t.gain and .mult say what it scored
#define LANDER_EV_CRASHED  2
#define LANDER_EV_LOWFUEL  4
#define LANDER_EV_OVER     8        // the last ship crashed

typedef enum { LANDER_FLYING, LANDER_LANDED, LANDER_CRASHED } lander_state;

typedef struct {
    int terrain[LANDER_POINTS];     // y of the point at x = 10 * i
    int pad_start[2], pad_len[2];   // pad 0 is x2, pad 1 is x5: first point, segments
    float x, y, vx, vy;             // the ship's center, px and px/step
    int angle;                      // degrees clockwise from up, a multiple of 15, -90..90
    int fuel;
    bool thrusting;                 // thrust applied by the last tick
    lander_state state;
    int ships;                      // left, counting the one flying
    long score;
    bool over;
    long gain;                      // points of the last landing
    int mult;                       // pad multiplier of the last landing
    uint32_t rng;
    unsigned events;
} lander_t;

// A new game: 3 ships, score 0, a first round.
void lander_init(lander_t *l, uint32_t seed);
// A new terrain and the ship back at the start (after a landing or a crash).
// Does nothing when the game is over.
void lander_next(lander_t *l);
// One turn of 15 degrees (dir -1 left, +1 right), up to 90 either way.
void lander_rotate(lander_t *l, int dir);
// One fixed step; thrust is the Up key. Does nothing unless flying.
void lander_tick(lander_t *l, bool thrust);
// Height of the terrain at x (any x, wrapped), interpolated.
float lander_ground(const lander_t *l, float x);
// The ship's two bottom corners, rotated.
void lander_feet(const lander_t *l, float xy[4]);
// Sine and cosine of an angle that is a multiple of 15 degrees within -90..90.
float lander_sin(int angle);
float lander_cos(int angle);
// The events since the last call; clears them.
unsigned lander_events(lander_t *l);
