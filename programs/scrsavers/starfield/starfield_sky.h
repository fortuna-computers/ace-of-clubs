// The star model of the starfield screen saver (task 9.29a): stars fly
// towards the viewer and are projected onto 320x240. Pure, no I/O.
#pragma once

#include <stdint.h>

#define SKY_STARS 200
#define SKY_W 320
#define SKY_H 240

typedef struct {
    float x, y;     // [-1, 1)
    float z;        // (0, 1]: 1 is far, 0 is at the viewer
} sky_star;

typedef struct {
    sky_star star[SKY_STARS];
    uint32_t rng;
} sky;

// A star's place on the screen, its color (palette index) and its size (1 or 2 pixels).
typedef struct {
    int x, y, size;
    uint8_t color;
} sky_dot;

void sky_init(sky *s, uint32_t seed);
// Move every star by speed * dt (z units: speed per second, dt in seconds).
void sky_step(sky *s, float speed, float dt);
// Where star i is drawn. False if it is off the screen (it is reborn at the next step).
int sky_project(const sky_star *st, sky_dot *out);
