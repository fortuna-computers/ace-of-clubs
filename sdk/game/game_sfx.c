// Beep and synth effects (task 9.17h1): the game_sfx_* calls and the slide
// step. A handle is the library's own (generation << 4 | slot) over a table
// of 16 slots; the kernel's handle is kept inside. A kernel ESTALE (the
// note ended or was stolen) frees the slot, so the handle goes stale.
#include "game_internal.h"
#include "game_audio_backend.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define NSLOTS 16

typedef struct {
    bool used;
    uint16_t gen;           // bumped each time the slot is taken
    int kh;                 // the kernel's handle
    int64_t start_us;
    uint32_t ms;            // 0: held
    uint32_t hz, hz_end;    // hz_end 0: no slide
    uint32_t cur_hz;        // what the kernel has now
    int level;
} slot_t;

static slot_t slots[NSLOTS];
static uint16_t next_gen = 1;

void gsfx_reset(void)
{
    memset(slots, 0, sizeof slots);
}

static slot_t *lookup(int h)
{
    if (h < 0)
        return NULL;
    slot_t *s = &slots[h & (NSLOTS - 1)];
    return s->used && s->gen == (h >> 4) ? s : NULL;
}

static void release_slot(slot_t *s)
{
    ga_synth_release(s->kh);        // ESTALE: already gone, nothing to do
    s->used = false;
}

void gsfx_release_all(void)
{
    for (int i = 0; i < NSLOTS; i++)
        if (slots[i].used)
            release_slot(&slots[i]);
}

void gsfx_step(int64_t now_us)
{
    for (int i = 0; i < NSLOTS; i++) {
        slot_t *s = &slots[i];
        if (!s->used || s->ms == 0)
            continue;
        int64_t t = now_us - s->start_us;
        if (t >= (int64_t)s->ms * 1000) {
            release_slot(s);
            continue;
        }
        if (s->hz_end == 0)
            continue;
        double f = (double)t / ((double)s->ms * 1000.0);
        uint32_t hz = (uint32_t)(s->hz * pow((double)s->hz_end / s->hz, f) + 0.5);
        if (hz == s->cur_hz)
            continue;
        if (ga_synth_set(s->kh, hz, s->level) < 0)
            s->used = false;        // ESTALE: stolen or ended
        else
            s->cur_hz = hz;
    }
}

int game_beep(void)
{
    if (!gaudio_is_open()) {
        errno = EBADF;
        return -1;
    }
    return ga_beep();
}

static int bad(const char *what)
{
    fprintf(stderr, "game: sfx: %s\n", what);
    errno = EINVAL;
    return -1;
}

int game_sfx_play(const game_sfx *sfx)
{
    if (sfx == NULL)
        return bad("NULL");
    if (sfx->wave > ACE_SYNTH_NOISE)
        return bad("bad wave");
    if (sfx->level > 100)
        return bad("level above 100");
    if (sfx->hz < ACE_SYNTH_HZ_MIN || sfx->hz > ACE_SYNTH_HZ_MAX)
        return bad("hz outside 20-20000");
    if (sfx->hz_end != 0 && (sfx->hz_end < ACE_SYNTH_HZ_MIN || sfx->hz_end > ACE_SYNTH_HZ_MAX))
        return bad("hz_end outside 20-20000");
    if (!gaudio_is_open()) {
        errno = EBADF;
        return -1;
    }
    bool env_zero = sfx->env.attack_ms == 0 && sfx->env.decay_ms == 0 &&
                    sfx->env.release_ms == 0 && sfx->env.sustain == 0;
    int result = -1, err = 0;
    gaudio_lock();
    int i = 0;
    while (i < NSLOTS && slots[i].used)
        i++;
    if (i == NSLOTS) {
        fprintf(stderr, "game: sfx: all %d slots in use\n", NSLOTS);
        err = EBUSY;
    } else {
        int kh = ga_synth_play(ACE_SYNTH_HIGH, sfx->wave, env_zero ? NULL : &sfx->env,
                               sfx->hz, sfx->level);
        if (kh < 0)
            err = errno;
        else {
            slot_t *s = &slots[i];
            s->used = true;
            s->gen = next_gen++ & 0x7FFF;
            if (s->gen == 0)
                s->gen = next_gen++ & 0x7FFF;
            s->kh = kh;
            s->start_us = gb_now_us();
            s->ms = sfx->ms;
            s->hz = s->cur_hz = sfx->hz;
            s->hz_end = sfx->ms ? sfx->hz_end : 0;   // a held sfx doesn't slide
            s->level = sfx->level;
            result = (s->gen << 4) | i;
        }
    }
    gaudio_unlock();
    if (result < 0)
        errno = err;            // the log and the unlock may have changed it
    return result;
}

void game_sfx_set(int h, uint32_t hz, int level)
{
    if (hz < ACE_SYNTH_HZ_MIN || hz > ACE_SYNTH_HZ_MAX || level < 0 || level > 100) {
        fprintf(stderr, "game: sfx: set: bad hz or level\n");
        return;
    }
    gaudio_lock();
    slot_t *s = lookup(h);
    if (s) {
        s->hz_end = 0;              // setting the pitch ends the slide
        s->level = level;
        s->cur_hz = hz;
        if (ga_synth_set(s->kh, hz, level) < 0)
            s->used = false;
    }
    gaudio_unlock();
}

void game_sfx_stop(int h)
{
    gaudio_lock();
    slot_t *s = lookup(h);
    if (s)
        release_slot(s);
    gaudio_unlock();
}
