#include "play_core.h"

#include <stdio.h>

void play_fmt_time(char *out, size_t n, uint32_t frames, uint32_t rate)
{
    uint32_t s = rate ? frames / rate : 0;
    if (s >= 3600)
        snprintf(out, n, "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
    else
        snprintf(out, n, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

void play_fmt_info(char *out, size_t n, const af_info_t *info)
{
    char bits[16], chan[24], dur[20];
    if (info->type == AF_MOD || info->type == AF_XM) {   // the rate and stereo are the mixer's, not the file's
        play_fmt_time(dur, sizeof dur, info->frames, info->rate);
        snprintf(out, n, "%s, %d channel%s, %s", info->type == AF_XM ? "XM" : "MOD", info->mod_channels, info->mod_channels == 1 ? "" : "s", dur);
        return;
    }
    if (info->type == AF_MP3)
        snprintf(bits, sizeof bits, "MP3 %d kbps", info->kbps);
    else if (info->src_float)
        snprintf(bits, sizeof bits, "float");
    else
        snprintf(bits, sizeof bits, "%d-bit", info->src_bits);
    if (info->src_channels == 1)
        snprintf(chan, sizeof chan, "mono");
    else if (info->src_channels == 2)
        snprintf(chan, sizeof chan, "stereo");
    else
        snprintf(chan, sizeof chan, "%d channels", info->src_channels);
    bool est = !info->exact;
    play_fmt_time(dur + est, sizeof dur - est, info->frames, info->rate);
    if (est)
        dur[0] = '~';
    snprintf(out, n, "%u Hz, %s, %s, %s", (unsigned)info->rate, bits, chan, dur);
}

uint32_t play_seek_target(uint32_t cur, int delta_s, uint32_t rate, uint32_t frames)
{
    int64_t t = (int64_t)cur + (int64_t)delta_s * (int64_t)rate;
    if (t < 0)
        return 0;
    if (t > (int64_t)frames)
        return frames;
    return (uint32_t)t;
}

// States: 0 idle, 1 after ESC, 2 after ESC [.
int play_key_feed(int *st, unsigned char c)
{
    int state = *st;
    *st = 0;
    if (state == 1) {
        if (c == '[')
            *st = 2;
        return PLAY_KEY_NONE;
    }
    if (state == 2)
        return c == 'C' ? PLAY_KEY_RIGHT : c == 'D' ? PLAY_KEY_LEFT : PLAY_KEY_NONE;
    switch (c) {
    case 0x1b: *st = 1; return PLAY_KEY_NONE;
    case ' ':  return PLAY_KEY_PAUSE;
    case 'n':  return PLAY_KEY_NEXT;
    case 'q':
    case 0x03: return PLAY_KEY_QUIT;    // Ctrl-C (ISIG is off)
    }
    return PLAY_KEY_NONE;
}
