#include "pcm_conv.h"

#include <string.h>

#define ONE 65536u   // 1.0 in Q16

bool pcm_conv_init(pcm_conv_t *c, uint32_t rate, int bits, int channels)
{
    if (rate < PCM_RATE_MIN || rate > PCM_RATE_MAX || (bits != 8 && bits != 16)
        || (channels != 1 && channels != 2))
        return false;
    memset(c, 0, sizeof *c);
    c->step_q16 = (uint32_t)((uint64_t)rate * ONE / 44100);
    // The first output frame lies one step after silence: at 44100 Hz it is the
    // first input frame itself, at lower rates it ramps up from silence.
    c->phase_q16 = c->step_q16;
    c->bits = bits;
    c->channels = channels;
    return true;
}

static size_t frame_bytes(const pcm_conv_t *c)
{
    return (size_t)(c->bits / 8) * (size_t)c->channels;
}

// Output frames the next input frame produces (depends only on the phase).
static size_t frames_out(const pcm_conv_t *c)
{
    return c->phase_q16 <= ONE ? (ONE - c->phase_q16) / c->step_q16 + 1 : 0;
}

static int16_t sample(const pcm_conv_t *c, const uint8_t *p)
{
    if (c->bits == 8)
        return (int16_t)(((int)p[0] - 128) * 256);
    return (int16_t)(p[0] | (p[1] << 8));
}

// Converts one input frame (fsz bytes at p) into out, which has room for frames_out().
static size_t convert_frame(pcm_conv_t *c, const uint8_t *p, int16_t *out)
{
    int16_t cur[2];
    cur[0] = sample(c, p);
    cur[1] = c->channels == 2 ? sample(c, p + c->bits / 8) : cur[0];
    size_t n = 0;
    while (c->phase_q16 <= ONE) {
        for (int ch = 0; ch < 2; ch++) {
            int64_t d = (int64_t)(cur[ch] - c->prev[ch]) * c->phase_q16;
            out[2 * n + ch] = (int16_t)(c->prev[ch] + (d >> 16));
        }
        n++;
        c->phase_q16 += c->step_q16;
    }
    c->phase_q16 -= ONE;
    c->prev[0] = cur[0];
    c->prev[1] = cur[1];
    return n;
}

size_t pcm_conv_run(pcm_conv_t *c, const uint8_t *in, size_t len, size_t *used,
                    int16_t *out, size_t out_max)
{
    size_t fsz = frame_bytes(c), pos = 0, made = 0;

    if (c->part_len > 0) {
        size_t need = fsz - (size_t)c->part_len;
        if (len < need) {
            memcpy(c->part + c->part_len, in, len);
            c->part_len += (int)len;
            *used = len;
            return 0;
        }
        if (frames_out(c) > out_max) {
            *used = 0;
            return 0;
        }
        memcpy(c->part + c->part_len, in, need);
        pos = need;
        c->part_len = 0;
        made += convert_frame(c, c->part, out);
    }
    while (len - pos >= fsz) {
        if (made + frames_out(c) > out_max) {
            *used = pos;
            return made;
        }
        made += convert_frame(c, in + pos, out + 2 * made);
        pos += fsz;
    }
    if (len > pos) {   // fewer bytes than a frame: carry them
        memcpy(c->part, in + pos, len - pos);
        c->part_len = (int)(len - pos);
        pos = len;
    }
    *used = pos;
    return made;
}
