// The game's music (task 9.17h2): an MML tune stepped by the audio thread.
// One music at a time; `kind` leaves room for a streamed file (9.17h4).
// Notes use ACE_SYNTH_LOW, so effects steal from them, never the reverse; a
// note that finds no free channel is skipped (counted, logged once per tune).
#include "game_internal.h"
#include "game_audio_backend.h"
#include "game_mml.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

enum { MK_NONE, MK_MML };

static struct {
    int kind;
    bool loop, paused, logged;
    mml_tune tune;
    int64_t start_us, paused_at;
    int cur[MML_VOICES];        // next event of each voice
    int handle[MML_VOICES];     // the kernel's handle of the voice's sounding note, or -1
    int skipped;
} m = { .handle = { -1, -1, -1, -1 } };

static int music_level = 100;

static void release_notes(void)
{
    for (int i = 0; i < MML_VOICES; i++) {
        if (m.handle[i] >= 0)
            ga_synth_release(m.handle[i]);      // ESTALE: already gone
        m.handle[i] = -1;
    }
}

static void clear(void)
{
    release_notes();
    mml_free(&m.tune);
    m.kind = MK_NONE;
    m.paused = false;
}

void gmusic_reset(void)
{
    memset(&m, 0, sizeof m);
    for (int i = 0; i < MML_VOICES; i++)
        m.handle[i] = -1;
    music_level = 100;
}

void gmusic_release_all(void)
{
    clear();
}

static void fire(int v, const mml_event *e)
{
    if (m.handle[v] >= 0) {
        ga_synth_release(m.handle[v]);
        m.handle[v] = -1;
    }
    if (!e->on)
        return;
    int level = e->level * music_level / 100;
    int h = ga_synth_play(ACE_SYNTH_LOW, e->wave, e->has_env ? &e->env : NULL, e->hz, level);
    if (h < 0) {
        m.skipped++;
        if (!m.logged) {
            m.logged = true;
            fprintf(stderr, "game: music: a note was skipped (no free channel)\n");
        }
        return;
    }
    m.handle[v] = h;
}

void gmusic_step(int64_t now_us)
{
    if (m.kind != MK_MML || m.paused)
        return;
    int64_t t = now_us - m.start_us;
    if (t >= m.tune.end_us) {
        // after the last event: fire what is left, then loop or stop
        for (int v = 0; v < m.tune.nvoices; v++)
            while (m.cur[v] < m.tune.v[v].n)
                fire(v, &m.tune.v[v].ev[m.cur[v]++]);
        if (!m.loop) {
            clear();
            return;
        }
        m.start_us += (t / m.tune.end_us) * m.tune.end_us;     // a stall skips whole rounds
        t = now_us - m.start_us;
        memset(m.cur, 0, sizeof m.cur);
    }
    for (int v = 0; v < m.tune.nvoices; v++) {
        mml_voice *mv = &m.tune.v[v];
        while (m.cur[v] < mv->n && mv->ev[m.cur[v]].at_us <= t)
            fire(v, &mv->ev[m.cur[v]++]);
    }
}

void gmusic_pause(bool on)
{
    if (m.kind != MK_MML || on == m.paused)
        return;
    if (on) {
        release_notes();
        m.paused_at = gb_now_us();
    } else {
        m.start_us += gb_now_us() - m.paused_at;
    }
    m.paused = on;
}

int game_music_mml(const char *mml, bool loop)
{
    if (!gaudio_is_open()) {
        errno = EBADF;
        return -1;
    }
    if (mml == NULL) {
        fprintf(stderr, "game: music: NULL text\n");
        errno = EINVAL;
        return -1;
    }
    mml_tune tune;
    char err[96];
    if (mml_parse(mml, &tune, err, sizeof err) < 0) {
        int e = errno;
        fprintf(stderr, "game: %s\n", err);
        errno = e;
        return -1;
    }
    gaudio_lock();
    bool was_paused = m.kind != MK_NONE && m.paused;
    clear();
    m.tune = tune;
    m.kind = MK_MML;
    m.loop = loop;
    m.logged = false;
    m.skipped = 0;
    memset(m.cur, 0, sizeof m.cur);
    m.start_us = gb_now_us();
    m.paused = was_paused;
    m.paused_at = m.start_us;
    gaudio_unlock();
    return 0;
}

void game_music_stop(void)
{
    gaudio_lock();
    clear();
    gaudio_unlock();
}

void game_music_level(int level)
{
    gaudio_lock();
    music_level = level < 0 ? 0 : level > 100 ? 100 : level;
    gaudio_unlock();
}

bool game_music_playing(void)
{
    gaudio_lock();
    bool r = m.kind != MK_NONE;
    gaudio_unlock();
    return r;
}
