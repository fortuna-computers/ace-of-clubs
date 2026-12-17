#include "lander_rules.h"

#include <stdlib.h>


#define GRAVITY 0.015f
#define THRUST 0.05f
#define START_X 40.0f
#define START_Y 30.0f
#define START_VX 0.4f
#define FOOT_X 5.0f                 // bottom corners, relative to the center
#define FOOT_Y 6.0f

// sin and cos of the ship's angle: it is always a multiple of 15 degrees, and
// the programs have no libm (the kernel exports no trig), so a table does it.
static const float sin15[13] = {   // -90, -75, ..., 90
-1.0000000f, -0.9659258f, -0.8660254f, -0.7071068f, -0.5000000f, -0.2588190f, 0.0000000f, 0.2588190f, 0.5000000f, 0.7071068f, 0.8660254f, 0.9659258f, 1.0000000f
};

float lander_sin(int angle) { return sin15[(angle + 90) / 15]; }
float lander_cos(int angle) { return sin15[(180 - abs(angle)) / 15]; }

static float absf(float v) { return v < 0 ? -v : v; }

static uint32_t rnd(lander_t *l)
{
    l->rng = l->rng * 1664525u + 1013904223u;
    return l->rng >> 8;
}

static void make_terrain(lander_t *l)
{
    int y = 170;
    for (int i = 0; i < LANDER_POINTS; i++) {
        y += (int)(rnd(l) % 41) - 20;
        if (y < LANDER_YMIN) y = LANDER_YMIN;
        if (y > LANDER_YMAX) y = LANDER_YMAX;
        l->terrain[i] = y;
    }
    // x2: 4 segments, x5: 3 segments. One starts in the left half and one in the right
    // (points 1-11 and 16-28), in random order, so they never overlap and end by point 32.
    int len[2] = { 4, 3 };
    bool swap = rnd(l) & 1;
    int start[2];
    start[swap ? 1 : 0] = 1 + (int)(rnd(l) % 11);
    start[swap ? 0 : 1] = 16 + (int)(rnd(l) % 13);
    for (int p = 0; p < 2; p++) {
        l->pad_start[p] = start[p];
        l->pad_len[p] = len[p];
        for (int i = start[p]; i <= start[p] + len[p]; i++)
            l->terrain[i] = l->terrain[start[p]];
    }
}

static void start_round(lander_t *l)
{
    make_terrain(l);
    l->x = START_X;
    l->y = START_Y;
    l->vx = START_VX;
    l->vy = 0;
    l->angle = 0;
    l->fuel = LANDER_FUEL;
    l->thrusting = false;
    l->state = LANDER_FLYING;
}

void lander_init(lander_t *l, uint32_t seed)
{
    *l = (lander_t){ .rng = seed, .ships = LANDER_SHIPS };
    start_round(l);
}

void lander_next(lander_t *l)
{
    if (!l->over)
        start_round(l);
}

void lander_rotate(lander_t *l, int dir)
{
    if (l->state != LANDER_FLYING)
        return;
    int a = l->angle + (dir < 0 ? -15 : 15);
    if (a >= -90 && a <= 90)
        l->angle = a;
}

static float wrap_x(float x)
{
    while (x < 0)
        x += LANDER_W;
    while (x >= LANDER_W)
        x -= LANDER_W;
    return x;
}

float lander_ground(const lander_t *l, float x)
{
    x = wrap_x(x);
    int i = (int)(x / 10);
    if (i >= LANDER_POINTS - 1)
        return (float)l->terrain[LANDER_POINTS - 1];
    float f = (x - 10 * i) / 10;
    return l->terrain[i] + (l->terrain[i + 1] - l->terrain[i]) * f;
}

void lander_feet(const lander_t *l, float xy[4])
{
    float s = lander_sin(l->angle), c = lander_cos(l->angle);
    for (int k = 0; k < 2; k++) {
        float lx = k ? FOOT_X : -FOOT_X;
        xy[2 * k] = l->x + lx * c - FOOT_Y * s;
        xy[2 * k + 1] = l->y + lx * s + FOOT_Y * c;
    }
}

// The pad both feet are on (0 or 1), or -1.
static int pad_under(const lander_t *l, const float xy[4])
{
    for (int p = 0; p < 2; p++) {
        float x0 = 10.0f * l->pad_start[p], x1 = x0 + 10.0f * l->pad_len[p];
        float a = wrap_x(xy[0]), b = wrap_x(xy[2]);
        if (a >= x0 && a <= x1 && b >= x0 && b <= x1)
            return p;
    }
    return -1;
}

static void touch(lander_t *l)
{
    l->thrusting = false;           // the engine is off once down: no flame, no drone
    float f[4];
    lander_feet(l, f);
    int pad = pad_under(l, f);
    bool soft = abs(l->angle) <= LANDER_MAX_TILT && absf(l->vy) < LANDER_MAX_VY
                && absf(l->vx) < LANDER_MAX_VX;
    if (pad >= 0 && soft) {
        l->mult = pad == 0 ? 2 : 5;
        l->gain = (50 + l->fuel / 10) * l->mult;
        l->score += l->gain;
        l->state = LANDER_LANDED;
        l->events |= LANDER_EV_LANDED;
        return;
    }
    l->state = LANDER_CRASHED;
    l->events |= LANDER_EV_CRASHED;
    if (--l->ships <= 0) {
        l->ships = 0;
        l->over = true;
        l->events |= LANDER_EV_OVER;
    }
}

void lander_tick(lander_t *l, bool thrust)
{
    if (l->state != LANDER_FLYING) {
        l->thrusting = false;
        return;
    }
    int before = l->fuel;
    l->thrusting = thrust && l->fuel > 0;
    l->vy += GRAVITY;
    if (l->thrusting) {
        l->vx += THRUST * lander_sin(l->angle);
        l->vy -= THRUST * lander_cos(l->angle);
        l->fuel--;
    }
    l->x = wrap_x(l->x + l->vx);
    l->y += l->vy;
    if (before >= LANDER_LOW_FUEL && l->fuel < LANDER_LOW_FUEL)
        l->events |= LANDER_EV_LOWFUEL;

    float f[4];
    lander_feet(l, f);
    for (int k = 0; k < 2; k++) {
        if (f[2 * k + 1] >= lander_ground(l, f[2 * k])) {
            touch(l);
            return;
        }
    }
}

unsigned lander_events(lander_t *l)
{
    unsigned e = l->events;
    l->events = 0;
    return e;
}
