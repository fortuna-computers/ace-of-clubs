// See game_mix.h.
#include "game_mix.h"

void gmix_voice_start(gmix_voice *v, const int16_t *pcm, uint32_t frames, int channels,
                      uint32_t rate, int level)
{
    v->pcm = pcm;
    v->frames = frames;
    v->channels = channels;
    v->pos = 0;
    v->step = ((uint64_t)rate << 32) / GMIX_RATE;
    v->level = level;
}

// Sample c of source frame i, linearly interpolated toward frame i + 1 (the
// last frame holds its value).
static int32_t at(const gmix_voice *v, uint32_t i, int c, uint32_t frac16)
{
    int32_t a = v->pcm[(size_t)i * v->channels + c];
    uint32_t j = i + 1 < v->frames ? i + 1 : i;
    int32_t b = v->pcm[(size_t)j * v->channels + c];
    return a + (int32_t)(((int64_t)(b - a) * frac16) >> 16);
}

bool gmix_voice_add(gmix_voice *v, int32_t *acc, int nframes)
{
    for (int n = 0; n < nframes; n++) {
        uint64_t i = v->pos >> 32;
        if (i >= v->frames)
            return false;
        uint32_t frac = (uint32_t)(v->pos >> 16) & 0xFFFF;
        int32_t l = at(v, (uint32_t)i, 0, frac);
        int32_t r = v->channels == 2 ? at(v, (uint32_t)i, 1, frac) : l;
        acc[2 * n] += l * v->level / 100;
        acc[2 * n + 1] += r * v->level / 100;
        v->pos += v->step;
    }
    return (v->pos >> 32) < v->frames;
}

void gmix_clip(int16_t *out, const int32_t *acc, int nframes)
{
    for (int i = 0; i < nframes * 2; i++) {
        int32_t s = acc[i];
        out[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
    }
}
