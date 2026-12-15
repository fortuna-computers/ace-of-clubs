// The game's music (tasks 9.17h2, h4): an MML tune stepped by the audio
// thread, or a WAV/MP3/MOD file decoded a block at a time by it (gmusic_decode,
// outside the audio lock; gmusic_mix adds the block to the stream's mix).
// One music at a time.
// Notes use ACE_SYNTH_LOW, so effects steal from them, never the reverse; a
// note that finds no free channel is skipped (counted, logged once per tune).
#include "game_internal.h"
#include "game_audio_backend.h"
#include "game_mix.h"
#include "game_mml.h"

#include <audiofile.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { MK_NONE, MK_MML, MK_FILE };

// The decoded source frames waiting to be mixed. A block of 256 output frames
// needs 256 * rate / 44100 + 3 of them, so 1024 frames cover rates to 175 kHz.
#define SRC_FRAMES 1024

static struct {
    int kind;
    bool loop, paused, logged;
    mml_tune tune;
    int64_t start_us, paused_at;
    int cur[MML_VOICES];        // next event of each voice
    int handle[MML_VOICES];     // the kernel's handle of the voice's sounding note, or -1
    int skipped;
    // file music
    af_t *af;
    af_t *decoding;             // the af the thread is decoding with the lock released
    uint32_t gen;               // changes at every start and stop of a file
    int channels;
    uint32_t rate;
    int src_n;                  // frames in src
    gmix_voice voice;           // over src; pos is relative to src[0]
    bool eof;                   // not looping and the file is read to its end
    char path[96];
    bool is_mod;                // the file music is a MOD
} m = { .handle = { -1, -1, -1, -1 } };

static int music_level = 100;
static int16_t src[SRC_FRAMES * 2];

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
    if (m.af) {
        if (m.af != m.decoding)         // the thread closes the one it is using
            af_close(m.af);
        m.af = NULL;
        m.gen++;
    }
    m.kind = MK_NONE;
    m.paused = false;
}

void gmusic_reset(void)
{
    uint32_t gen = m.gen;
    memset(&m, 0, sizeof m);
    m.gen = gen;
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
    if (m.kind == MK_FILE) {
        m.paused = on;                  // decoding and mixing stop; nothing to release
        return;
    }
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

// ---- music files (9.17h4) ----

// Source frames the next block needs.
static int need_frames(void)
{
    return (int)((((uint64_t)GSOUND_BLOCK * m.voice.step) >> 32) + 3);
}

// Thread only, lock not held: tops src up for the next block. The lock is
// taken to look and to commit; the decode itself runs without it, so game
// calls never wait on an MP3 frame.
void gmusic_decode(void)
{
    gaudio_lock();
    if (m.kind != MK_FILE || m.paused || m.eof) {
        gaudio_unlock();
        return;
    }
    af_t *af = m.af;
    uint32_t gen = m.gen;
    int n = m.src_n, need = need_frames(), ch = m.channels;
    bool loop = m.loop;
    m.decoding = af;
    gaudio_unlock();

    bool eof = false, failed = false;
    int err = 0, rewound = 0;
    while (n < need) {
        long got = af_read(af, src + (size_t)n * ch, (size_t)(need - n));
        if (got < 0) {
            err = errno;
            failed = true;
            break;
        }
        if (got > 0) {
            n += (int)got;
            rewound = 0;
            continue;
        }
        if (!loop || rewound || af_seek(af, 0) < 0) {   // the end (or an empty file)
            eof = true;
            break;
        }
        rewound = 1;
    }

    gaudio_lock();
    m.decoding = NULL;
    if (gen != m.gen) {                 // stopped or replaced meanwhile: ours to close
        af_close(af);
    } else if (failed) {
        fprintf(stderr, "game: music: %s: %s\n", m.path, strerror(err));
        clear();
    } else {
        m.src_n = n;
        m.eof = eof;
    }
    gaudio_unlock();
}

// Lock held, not paused: adds the next block of the file to acc.
void gmusic_mix(int32_t *acc, int nframes)
{
    if (m.kind != MK_FILE || m.paused)
        return;
    gmix_voice *v = &m.voice;
    v->pcm = src;
    v->frames = (uint32_t)m.src_n;
    v->level = music_level;
    bool more = gmix_voice_add(v, acc, nframes);
    uint64_t used = v->pos >> 32;
    if (used > (uint64_t)m.src_n)
        used = (uint64_t)m.src_n;
    memmove(src, src + used * m.channels, (size_t)(m.src_n - used) * m.channels * sizeof *src);
    m.src_n -= (int)used;
    v->pos -= used << 32;
    if (m.eof && (!more || m.src_n == 0))
        clear();                        // played to its end
}

static bool music_is_mod(void)
{
    gaudio_lock();
    bool r = m.kind == MK_FILE && m.is_mod;
    gaudio_unlock();
    return r;
}

int game_music_file(const char *path, bool loop)
{
    if (!gaudio_is_open())
        return errno = EBADF, -1;
    if (path == NULL)
        return errno = EINVAL, -1;
    af_info_t info;
    af_t *af = af_open(path, &info);
    for (int tries = 0; !af && errno == EBUSY && tries < 30; tries++) {
        if (tries == 0 && music_is_mod())
            game_music_stop();          // a MOD plays only one at a time: let go of ours
        struct timespec ts = { 0, 10 * 1000000 };
        nanosleep(&ts, NULL);           // the thread may still be closing it
        af = af_open(path, &info);
    }
    if (!af)
        return -1;
    int e = EINVAL;
    if (info.rate == 0 || info.channels < 1 || info.channels > 2)
        goto bad;
    gmix_voice probe;
    gmix_voice_start(&probe, NULL, 0, info.channels, info.rate, 100);
    if ((int)(((uint64_t)GSOUND_BLOCK * probe.step >> 32) + 3) > SRC_FRAMES)
        goto bad;                       // a rate the buffer cannot cover
    if (gsound_open_stream() < 0) {
        e = errno;
        goto bad;
    }
    gaudio_lock();
    bool was_paused = m.kind != MK_NONE && m.paused;
    clear();
    m.af = af;
    m.gen++;
    m.kind = MK_FILE;
    m.loop = loop;
    m.is_mod = info.type == AF_MOD;
    m.eof = false;
    m.paused = was_paused;
    m.channels = info.channels;
    m.rate = info.rate;
    m.src_n = 0;
    snprintf(m.path, sizeof m.path, "%s", path);
    gmix_voice_start(&m.voice, src, 0, info.channels, info.rate, 100);
    gaudio_unlock();
    return 0;
bad:
    af_close(af);
    errno = e;
    return -1;
}
