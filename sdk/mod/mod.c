// MOD reader: see mod.h. Wraps micromod (Martin Cameron, BSD-3; micromod.c and
// micromod.h unchanged from github.com/martincameron/micromod, micromod-c/,
// commit 83b5d9aebddb528ea177e115b0afed5d75f6b92a, vendored 2026-12-14).
//
// micromod.c is #included, not compiled on its own: its tick stepper
// (sequence_tick, tick_len) is static, and seek needs it to find tick
// boundaries without mixing.
#include "mod.h"
#include "micromod.c"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HEADER_LEN  1084
#define MAX_FRAMES  ((uint32_t)MOD_RATE * 3600)   // a song longer than this is refused

struct mod {
    uint8_t *data;
    bool     owned;
    uint32_t frames, pos;
};

static mod_t *open_mod;     // micromod's state is global: one MOD at a time

// Restarts the song and steps whole ticks while the next one still ends at or
// before target (the loop of micromod_calculate_song_duration). Returns the
// frames of the ticks stepped; *ended tells whether the song's end was reached.
static uint32_t walk(uint32_t target, bool *ended)
{
    uint32_t pos = 0;
    *ended = false;
    micromod_set_position(0);
    for (;;) {
        if ((uint64_t)pos + (uint64_t)tick_len > target) break;
        pos += (uint32_t)tick_len;
        if (sequence_tick()) { *ended = true; break; }
    }
    return pos;
}

// Takes data (owned or not) and starts the song. On failure frees owned data.
static mod_t *start(uint8_t *data, bool owned, mod_info_t *info)
{
    mod_t *m = calloc(1, sizeof *m);
    int err = ENOMEM;
    if (!m) goto fail;
    if (micromod_initialise((signed char *)data, MOD_RATE) < 0) { err = EINVAL; goto fail; }
    bool ended;
    m->frames = walk(MAX_FRAMES, &ended);
    if (!ended) { err = EINVAL; goto fail; }
    micromod_set_position(0);
    m->data = data;
    m->owned = owned;
    if (info) {
        char name[24];
        micromod_get_string(0, name);
        size_t n = strlen(name);
        while (n > 0 && name[n - 1] == ' ') n--;
        memcpy(info->title, name, n);
        info->title[n] = 0;
        info->rate = MOD_RATE;
        info->channels = 2;
        info->frames = m->frames;
        info->mod_channels = (int)num_channels;
    }
    open_mod = m;
    return m;
fail:
    if (owned) free(data);
    free(m);
    errno = err;
    return NULL;
}

// Bytes of header and patterns: what a file must hold at least.
static size_t pattern_end(const uint8_t *header)
{
    long ch = calculate_num_channels((signed char *)header);
    return HEADER_LEN + (size_t)4 * ch * 64 * calculate_num_patterns((signed char *)header);
}

int mod_sniff(const void *header, size_t len)
{
    return len >= HEADER_LEN && micromod_calculate_mod_file_len((signed char *)header) >= 0;
}

mod_t *mod_open(const char *path, mod_info_t *info)
{
    if (open_mod) { errno = EBUSY; return NULL; }
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    uint8_t header[HEADER_LEN];
    uint8_t *data = NULL;
    int err = EINVAL;
    size_t got = 0;
    while (got < HEADER_LEN) {
        ssize_t r = read(fd, header + got, HEADER_LEN - got);
        if (r < 0) { if (errno == EINTR) continue; err = errno; goto fail; }
        if (r == 0) break;
        got += (size_t)r;
    }
    if (got < HEADER_LEN) goto fail;
    long need = micromod_calculate_mod_file_len((signed char *)header);
    if (need < 0) goto fail;
    if ((unsigned long)need > MOD_MAX_BYTES) { err = EFBIG; goto fail; }
    data = malloc((size_t)need);
    if (!data) { err = ENOMEM; goto fail; }
    memcpy(data, header, HEADER_LEN);
    while (got < (size_t)need) {
        ssize_t r = read(fd, data + got, (size_t)need - got);
        if (r < 0) { if (errno == EINTR) continue; err = errno; goto fail; }
        if (r == 0) break;
        got += (size_t)r;
    }
    // Truncated sample data is common in MODs found online: pad it with
    // silence (OPEN_QUESTIONS "MOD truncated samples"). A cut pattern is not.
    if (got < pattern_end(header)) goto fail;
    memset(data + got, 0, (size_t)need - got);
    close(fd);
    return start(data, true, info);
fail:
    close(fd);
    free(data);
    errno = err;
    return NULL;
}

mod_t *mod_open_mem(const void *buf, size_t len, mod_info_t *info)
{
    if (open_mod) { errno = EBUSY; return NULL; }
    if (len < HEADER_LEN) { errno = EINVAL; return NULL; }
    long need = micromod_calculate_mod_file_len((signed char *)buf);
    if (need < 0) { errno = EINVAL; return NULL; }
    if ((unsigned long)need > MOD_MAX_BYTES) { errno = EFBIG; return NULL; }
    if (len < (size_t)need) { errno = EINVAL; return NULL; }
    return start((uint8_t *)buf, false, info);
}

long mod_read(mod_t *m, int16_t *out, size_t nframes)
{
    uint32_t left = m->frames - m->pos;
    size_t n = nframes < left ? nframes : left;
    if (n == 0) return 0;
    memset(out, 0, n * 4);              // micromod adds into the buffer
    micromod_get_audio(out, (long)n);
    // micromod pans hard left and right; blend a quarter of each side into
    // the other, which is kinder on headphones.
    for (size_t i = 0; i < n; i++) {
        int l = out[2 * i], r = out[2 * i + 1];
        out[2 * i]     = (int16_t)((3 * l + r) / 4);
        out[2 * i + 1] = (int16_t)((3 * r + l) / 4);
    }
    m->pos += (uint32_t)n;
    return (long)n;
}

int mod_seek(mod_t *m, uint32_t frame)
{
    if (frame > m->frames) frame = m->frames;
    bool ended;
    uint32_t to = walk(frame, &ended);
    // Replay up to the tick without mixing: a NULL buffer advances the
    // samples (and their loops) so notes that began earlier sound in phase.
    micromod_set_position(0);
    micromod_get_audio(NULL, (long)to);
    m->pos = to;
    return 0;
}

uint32_t mod_tell(const mod_t *m) { return m->pos; }

void mod_close(mod_t *m)
{
    if (!m) return;
    if (m->owned) free(m->data);
    if (open_mod == m) open_mod = NULL;
    free(m);
}
