// See fake_audio.h.
#include "fake_audio.h"
#include "game_audio_backend.h"

#include <errno.h>
#include <stddef.h>

#define MAXC 256
static fa_call calls[MAXC];
static int n, next_handle, fail[4];

void fa_reset(void) { n = 0; next_handle = 16; for (int i = 0; i < 4; i++) fail[i] = 0; }
int fa_count(void) { return n; }
const fa_call *fa_get(int i) { return &calls[i]; }
void fa_fail(fa_kind kind, int err) { fail[kind] = err; }

static fa_call *rec(fa_kind k)
{
    fa_call *c = &calls[n < MAXC ? n++ : MAXC - 1];
    *c = (fa_call){ .kind = k };
    return c;
}

static int failed(fa_kind k)
{
    if (!fail[k])
        return 0;
    errno = fail[k];
    return -1;
}

bool ga_threaded(void) { return false; }

int ga_beep(void)
{
    rec(FA_BEEP);
    return failed(FA_BEEP);
}

int ga_synth_play(int prio, int wave, const ace_adsr_t *env, uint32_t hz, int level)
{
    fa_call *c = rec(FA_PLAY);
    c->prio = prio; c->wave = wave; c->hz = hz; c->level = level; c->has_env = env != NULL;
    if (failed(FA_PLAY))
        return -1;
    c->handle = next_handle++;
    return c->handle;
}

int ga_synth_set(int h, uint32_t hz, int level)
{
    fa_call *c = rec(FA_SET);
    c->handle = h; c->hz = hz; c->level = level;
    return failed(FA_SET);
}

int ga_synth_release(int h)
{
    rec(FA_RELEASE)->handle = h;
    return failed(FA_RELEASE);
}
