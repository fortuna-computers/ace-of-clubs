#include "mix.h"

#include <stdbool.h>
#include <string.h>

#define PEAK_MAX 32767
// The limiter's gain climbs back to 1.0 by this fraction of full a block:
// about 200 ms at 256 frames a block and 44.1 kHz.
#define RELEASE_BLOCKS 35

void mix_init(mix_state_t *s)
{
    s->gain_q16 = mix_volume_gain(50);
    s->lim_q16 = MIX_UNITY;
}

uint32_t mix_volume_gain(int v)
{
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    return (uint32_t)((uint64_t)v * v * MIX_UNITY / 10000);
}

int mix_parse_volume(const char *s)
{
    int v = 0, digits = 0;
    for (; *s >= '0' && *s <= '9'; s++) {
        v = v * 10 + (*s - '0');
        if (++digits > 3) return -1;
    }
    bool end = *s == '\0' || (*s == '\n' && s[1] == '\0');
    if (digits == 0 || !end)
        return -1;
    return v <= 100 ? v : -1;
}

bool mix_sources(const mix_fill_fn *fills, size_t nfills, int32_t *acc, size_t nframes)
{
    memset(acc, 0, 2 * nframes * sizeof *acc);
    bool active = false;
    for (size_t i = 0; i < nfills; i++)
        if (fills[i](acc, nframes))
            active = true;
    return active;
}

static int32_t clamp(int64_t v)
{
    return v > PEAK_MAX ? PEAK_MAX : v < -PEAK_MAX ? -PEAK_MAX : (int32_t)v;
}

bool mix_block(mix_state_t *s, int32_t *acc, int16_t *out, size_t nframes,
               uint32_t target_gain)
{
    // 1. Volume, with a linear ramp so a change makes no click.
    int64_t g0 = s->gain_q16, g1 = target_gain;
    int64_t peak = 0;
    for (size_t i = 0; i < nframes; i++) {
        int64_t g = g0 + (g1 - g0) * (int64_t)(i + 1) / (int64_t)nframes;
        for (int c = 0; c < 2; c++) {
            int64_t v = (int64_t)acc[2 * i + c] * g / MIX_UNITY;
            acc[2 * i + c] = (int32_t)v;
            int64_t a = v < 0 ? -v : v;
            if (a > peak) peak = a;
        }
    }
    s->gain_q16 = target_gain;

    // 2. Limiter: instant attack, slow release.
    uint32_t lim0 = s->lim_q16, lim1;
    if (peak * lim0 > (int64_t)PEAK_MAX * MIX_UNITY) {
        lim1 = (uint32_t)((int64_t)PEAK_MAX * MIX_UNITY / peak);
    } else {
        lim1 = lim0 + MIX_UNITY / RELEASE_BLOCKS;
        if (lim1 > MIX_UNITY) lim1 = MIX_UNITY;
    }
    for (size_t i = 0; i < nframes; i++) {
        int64_t l = (int64_t)lim0 + ((int64_t)lim1 - lim0) * (int64_t)(i + 1) / (int64_t)nframes;
        for (int c = 0; c < 2; c++)
            out[2 * i + c] = (int16_t)clamp((int64_t)acc[2 * i + c] * l / MIX_UNITY);
    }
    s->lim_q16 = lim1;
    return lim1 < MIX_UNITY;
}
