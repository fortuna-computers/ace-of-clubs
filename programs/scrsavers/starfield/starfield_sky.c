#include "starfield_sky.h"

#define Z_MIN 0.02f
#define Z_NEAR 0.15f            // below this a star is a 2x2 block
#define Z_MID 0.33f
#define Z_FAR 0.66f

// The card has no gray (DECISIONS: the 16 colors are a resistor DAC): the
// depth shades are blue, light blue and white.
#define COLOR_FAR 1
#define COLOR_MID 7
#define COLOR_NEAR 15

static uint32_t next(sky *s)
{
    s->rng = s->rng * 1664525u + 1013904223u;       // a small LCG; the high bits are the good ones
    return s->rng >> 8;
}

// A float in [-1, 1).
static float unit(sky *s)
{
    return (float)(next(s) & 0xFFFF) / 32768.0f - 1.0f;
}

static void reborn(sky *s, sky_star *st)
{
    st->x = unit(s);
    st->y = unit(s);
    st->z = 1.0f;
}

void sky_init(sky *s, uint32_t seed)
{
    s->rng = seed;
    for (int i = 0; i < SKY_STARS; i++) {
        reborn(s, &s->star[i]);
        // Spread the first frame over the whole depth.
        s->star[i].z = 0.05f + 0.95f * (float)(next(s) & 0xFFFF) / 65536.0f;
    }
}

int sky_project(const sky_star *st, sky_dot *out)
{
    if (st->z <= Z_MIN)
        return 0;
    float px = SKY_W / 2 + st->x / st->z * 160.0f;
    float py = SKY_H / 2 + st->y / st->z * 120.0f;
    if (px < 0 || py < 0 || px >= SKY_W || py >= SKY_H)
        return 0;
    out->size = st->z < Z_NEAR ? 2 : 1;
    out->x = (int)px;
    out->y = (int)py;
    if (out->x + out->size > SKY_W)
        out->x = SKY_W - out->size;
    if (out->y + out->size > SKY_H)
        out->y = SKY_H - out->size;
    out->color = st->z > Z_FAR ? COLOR_FAR : st->z > Z_MID ? COLOR_MID : COLOR_NEAR;
    return 1;
}

void sky_step(sky *s, float speed, float dt)
{
    for (int i = 0; i < SKY_STARS; i++) {
        sky_star *st = &s->star[i];
        st->z -= speed * dt;
        sky_dot d;
        if (!sky_project(st, &d))
            reborn(s, st);
    }
}
