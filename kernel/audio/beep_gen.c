#include "beep_gen.h"

#include <math.h>

#define TABLE_SIZE 256   // one full period; nearest entry, no sinf per sample

static int16_t table[TABLE_SIZE];

void beep_gen_init_table(void)
{
    for (int i = 0; i < TABLE_SIZE; i++)
        table[i] = (int16_t)lrintf(sinf(6.2831853f * (float)i / TABLE_SIZE) * BEEP_AMP);
}

void beep_gen_init(beep_gen_t *g)
{
    g->pos = BEEP_FRAMES;
    g->phase = 0;
}

void beep_gen_start(beep_gen_t *g)
{
    g->pos = 0;
}

bool beep_gen_fill(beep_gen_t *g, int32_t *acc, size_t nframes)
{
    if (g->pos >= BEEP_FRAMES)
        return false;
    // 880 * 2^32 / 44100, rounded: the pitch error is far below an audible one.
    const uint32_t step = (uint32_t)(((uint64_t)BEEP_HZ << 32) / 44100u);
    for (size_t i = 0; i < nframes && g->pos < BEEP_FRAMES; i++, g->pos++) {
        int32_t v = table[g->phase >> 24];
        g->phase += step;
        uint32_t left = BEEP_FRAMES - g->pos;   // frames to the end, counting this one
        if (g->pos < BEEP_FADE)
            v = v * (int32_t)g->pos / BEEP_FADE;
        else if (left <= BEEP_FADE)
            v = v * (int32_t)(left - 1) / BEEP_FADE;
        acc[2 * i] += v;
        acc[2 * i + 1] += v;
    }
    return true;
}
