// See fake_audio.h.
#include "fake_audio.h"
#include "game_audio_backend.h"

#include <errno.h>
#include <stddef.h>

#define MAXC 256
static fa_call calls[MAXC];
static int n, next_handle, fail[4];

static int pcm_err, pcm_opens, pcm_closes;
#define PCMCAP 65536
static int16_t pcm[PCMCAP * 2];
static size_t pcm_n;

void fa_reset(void) { pcm_err = pcm_opens = pcm_closes = 0; pcm_n = 0; n = 0; next_handle = 16; for (int i = 0; i < 4; i++) fail[i] = 0; }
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

void fa_pcm_fail(int err) { pcm_err = err; }
int fa_pcm_opens(void) { return pcm_opens; }
int fa_pcm_closes(void) { return pcm_closes; }
size_t fa_pcm_frames(void) { return pcm_n; }
const int16_t *fa_pcm_data(void) { return pcm; }

int ga_pcm_open(void)
{
    if (pcm_err) {
        errno = pcm_err;
        return -1;
    }
    pcm_opens++;
    return 0;
}

int ga_pcm_write(const int16_t *f, size_t nframes)
{
    for (size_t i = 0; i < nframes; i++, pcm_n++)
        if (pcm_n < PCMCAP) {
            pcm[2 * pcm_n] = f[2 * i];
            pcm[2 * pcm_n + 1] = f[2 * i + 1];
        }
    return 0;
}

void ga_pcm_close(void) { pcm_closes++; }
