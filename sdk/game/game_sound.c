// Loaded sounds and the game's one PCM stream (task 9.17h3). A sound is
// decoded whole into PSRAM (its own rate and channels); play starts a voice
// (game_mix.c) that the audio thread mixes into the stream with the other
// voices. Handles carry a generation, so a stale one never reaches a reused
// slot. Everything but the decode runs under the audio lock.
#include "game_internal.h"
#include "game_audio_backend.h"
#include "game_mix.h"

#include <stdint.h>
#include <audiofile.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NSOUNDS 32
#define NVOICES 8
#define SLOT_BITS 5

typedef struct {
    int16_t *pcm;           // NULL: the slot is free
    uint32_t frames;
    int channels;
    uint32_t rate;
    uint32_t gen;
} sound;

typedef struct {
    gmix_voice v;
    int snd;                // slot index
    uint64_t seq;           // start order, for stealing the oldest
    bool active;
} voice;

static sound sounds[NSOUNDS];
static voice voices[NVOICES];
static uint64_t seq;
static bool stream_open, paused;
static int32_t acc[GSOUND_BLOCK * 2];

void gsound_reset(void)
{
    memset(voices, 0, sizeof voices);
    stream_open = paused = false;
    seq = 0;
}

void gsound_release_all(void)
{
    for (int i = 0; i < NSOUNDS; i++) {
        free(sounds[i].pcm);        // the generation stays: handles of a past open are stale
        sounds[i].pcm = NULL;
    }
    memset(voices, 0, sizeof voices);
    if (stream_open)
        ga_pcm_close();
    stream_open = false;
}

bool gsound_streaming(void) { return stream_open; }
void gsound_pause(bool on) { paused = on; }

void gsound_mix(int16_t *out)
{
    memset(acc, 0, sizeof acc);
    if (!paused) {
        for (int i = 0; i < NVOICES; i++)
            if (voices[i].active && !gmix_voice_add(&voices[i].v, acc, GSOUND_BLOCK))
                voices[i].active = false;
        gmusic_mix(acc, GSOUND_BLOCK);
    }
    gmix_clip(out, acc, GSOUND_BLOCK);
}

static int fail(int err)
{
    errno = err;
    return -1;
}

// Opens the stream on the first load (before decoding, so EBUSY is quick).
int gsound_open_stream(void)
{
    int rc = 0, err = 0;
    gaudio_lock();
    if (!stream_open) {
        if (ga_pcm_open() < 0) {
            err = errno;
            rc = -1;
            fprintf(stderr, "game: sound: no PCM stream: %s\n", strerror(err));
        } else {
            stream_open = true;
        }
    }
    gaudio_unlock();
    if (rc < 0)
        errno = err;
    return rc;
}

// Reads the whole file as 16-bit frames into a malloc'd buffer.
static int16_t *decode(af_t *a, const af_info_t *info, uint32_t *frames)
{
    size_t cap = info->frames ? info->frames : 4096;
    size_t n = 0;
    int ch = info->channels;
    // A crafted file can claim any frame count: keep cap * ch * 2 from wrapping.
    if (ch < 1 || cap > (SIZE_MAX / 2) / (size_t)ch / sizeof(int16_t)) {
        errno = ENOMEM;
        return NULL;
    }
    int16_t *buf = malloc(cap * ch * sizeof *buf);
    if (!buf)
        return NULL;
    for (;;) {
        if (n == cap) {
            if (cap > (SIZE_MAX / 2) / (size_t)ch / sizeof(int16_t)) {
                free(buf);
                errno = ENOMEM;
                return NULL;
            }
            cap *= 2;
            int16_t *nb = realloc(buf, cap * ch * sizeof *buf);
            if (!nb) {
                free(buf);
                errno = ENOMEM;
                return NULL;
            }
            buf = nb;
        }
        long got = af_read(a, buf + n * ch, cap - n);
        if (got < 0) {
            int e = errno;
            free(buf);
            errno = e;
            return NULL;
        }
        if (got == 0)
            break;
        n += (size_t)got;
    }
    *frames = (uint32_t)n;
    return buf;
}

static int store(int16_t *pcm, uint32_t frames, const af_info_t *info)
{
    int result = -1;
    gaudio_lock();
    if (!gaudio_is_open()) {
        errno = EBADF;
    } else {
        int i = 0;
        while (i < NSOUNDS && sounds[i].pcm)
            i++;
        if (i == NSOUNDS) {
            fprintf(stderr, "game: sound: all %d handles in use\n", NSOUNDS);
            errno = ENOSPC;
        } else {
            sounds[i].pcm = pcm;
            sounds[i].frames = frames;
            sounds[i].channels = info->channels;
            sounds[i].rate = info->rate;
            sounds[i].gen++;
            result = (int)(sounds[i].gen << SLOT_BITS | (uint32_t)i);
            pcm = NULL;
        }
    }
    gaudio_unlock();
    free(pcm);
    return result;
}

static int load(af_t *a, const af_info_t *info)
{
    if (!a)
        return -1;
    if (info->rate == 0 || info->channels < 1 || info->channels > 2) {
        af_close(a);
        return fail(EINVAL);
    }
    uint32_t frames = 0;
    int16_t *pcm = decode(a, info, &frames);
    int e = errno;
    af_close(a);
    if (!pcm)
        return fail(e);
    if (frames == 0) {
        free(pcm);
        return fail(EINVAL);
    }
    return store(pcm, frames, info);
}

int game_sound_load(const char *path)
{
    if (!path || !gaudio_is_open())
        return fail(path ? EBADF : EINVAL);
    if (gsound_open_stream() < 0)
        return -1;
    af_info_t info;
    return load(af_open(path, &info), &info);
}

int game_sound_load_mem(const void *buf, size_t n)
{
    if (!buf || !gaudio_is_open())
        return fail(buf ? EBADF : EINVAL);
    if (gsound_open_stream() < 0)
        return -1;
    af_info_t info;
    return load(af_open_mem(buf, n, &info), &info);
}

// The slot of a live handle, or -1 (lock held).
static int find(int snd)
{
    if (snd < 0)
        return -1;
    int i = snd & ((1 << SLOT_BITS) - 1);
    if (!sounds[i].pcm || sounds[i].gen != (uint32_t)snd >> SLOT_BITS)
        return -1;
    return i;
}

int game_sound_play(int snd, int level)
{
    if (level < 0 || level > 100)
        return fail(EINVAL);
    int rc = -1, err = EBADF;
    gaudio_lock();
    int i = gaudio_is_open() ? find(snd) : -1;
    if (i >= 0) {
        int v = 0;
        for (int k = 0; k < NVOICES; k++) {
            if (!voices[k].active) {
                v = k;
                break;
            }
            if (voices[k].seq < voices[v].seq)
                v = k;
        }
        gmix_voice_start(&voices[v].v, sounds[i].pcm, sounds[i].frames, sounds[i].channels,
                         sounds[i].rate, level);
        voices[v].snd = i;
        voices[v].seq = ++seq;
        voices[v].active = true;
        rc = 0;
    }
    gaudio_unlock();
    if (rc < 0)
        errno = err;
    return rc;
}

void game_sound_free(int snd)
{
    gaudio_lock();
    int i = gaudio_is_open() ? find(snd) : -1;
    if (i >= 0) {
        for (int k = 0; k < NVOICES; k++)
            if (voices[k].active && voices[k].snd == i)
                voices[k].active = false;
        free(sounds[i].pcm);
        sounds[i].pcm = NULL;
    }
    gaudio_unlock();
}
