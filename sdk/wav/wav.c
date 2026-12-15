// WAV reader: see wav.h. The parser and the converter read through one small
// "source" (a file or a memory block), so both kinds of open share all code.
#include "wav.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RAW_BUF 4096

struct wav {
    int            fd;         // -1 for a memory source
    const uint8_t *mem;
    uint64_t       len;        // size of the source
    uint64_t       fpos;       // where the file offset is (file source)
    uint64_t       data_off;
    uint32_t       frames, cur;
    int            block;      // bytes per source frame
    int            bits, src_channels, out_channels;
    bool           is_float;
    uint8_t        buf[RAW_BUF];
};

static uint32_t le16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (le16(p + 2) << 16); }

// Gives n bytes at offset off: a pointer into memory, or into w->buf (n <=
// RAW_BUF). NULL with errno 0 when the source ends early.
static const uint8_t *src_get(wav_t *w, uint64_t off, size_t n)
{
    if (off + n > w->len) { errno = 0; return NULL; }
    if (w->mem) return w->mem + off;
    if (w->fpos != off) {
        if (lseek(w->fd, (off_t)off, SEEK_SET) < 0) return NULL;
        w->fpos = off;
    }
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(w->fd, w->buf + got, n - got);
        if (r < 0) { if (errno == EINTR) continue; w->fpos = (uint64_t)-1; return NULL; }
        if (r == 0) { w->fpos = off + got; errno = 0; return NULL; }
        got += (size_t)r;
    }
    w->fpos = off + n;
    return w->buf;
}

// Parses the headers. 0, or -1 and errno.
static int parse(wav_t *w, wav_info_t *info)
{
    const uint8_t *h = src_get(w, 0, 12);
    if (!h) { if (errno == 0) errno = EINVAL; return -1; }
    if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { errno = EINVAL; return -1; }

    bool have_fmt = false;
    uint32_t rate = 0;
    uint64_t off = 12;
    for (;;) {
        h = src_get(w, off, 8);
        if (!h) { if (errno == 0) errno = EINVAL; return -1; }   // no data chunk
        uint32_t size = le32(h + 4);
        char id[4]; memcpy(id, h, 4);
        uint64_t body = off + 8;

        if (!memcmp(id, "fmt ", 4)) {
            if (size < 16 || body + size > w->len || size > RAW_BUF) { errno = EINVAL; return -1; }
            const uint8_t *f = src_get(w, body, size);
            if (!f) { if (errno == 0) errno = EINVAL; return -1; }
            uint32_t tag = le16(f);
            int ch = (int)le16(f + 2);
            rate = le32(f + 4);
            uint32_t align = le16(f + 12);
            int bits = (int)le16(f + 14);
            if (tag == 0xFFFE) {
                if (size < 40) { errno = EINVAL; return -1; }
                tag = le16(f + 24);     // first two bytes of the subformat GUID
            }
            if (ch == 0) { errno = EINVAL; return -1; }
            bool fl = tag == 3;
            if (!((tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) ||
                  (fl && bits == 32))) { errno = ENOTSUP; return -1; }
            if (align != (uint32_t)ch * (uint32_t)(bits / 8)) { errno = EINVAL; return -1; }
            if (align > RAW_BUF) { errno = ENOTSUP; return -1; }    // wav_read needs a block per buffer
            if (rate < 8000 || rate > 48000) { errno = ENOTSUP; return -1; }
            w->src_channels = ch;
            w->out_channels = ch > 2 ? 2 : ch;
            w->bits = bits;
            w->is_float = fl;
            w->block = (int)align;
            have_fmt = true;
        } else if (!memcmp(id, "data", 4)) {
            if (!have_fmt) { errno = EINVAL; return -1; }
            uint64_t avail = w->len - body;     // body <= len: src_get(off, 8) succeeded
            uint64_t dsize = size;
            if (size == 0 || size == 0xFFFFFFFFu || dsize > avail) dsize = avail;
            w->data_off = body;
            w->frames = (uint32_t)(dsize / (uint64_t)w->block);
            break;
        }
        off = body + size + (size & 1);
    }

    if (info) {
        info->rate = rate;
        info->channels = w->out_channels;
        info->frames = w->frames;
        info->src_bits = w->bits;
        info->src_float = w->is_float;
        info->src_channels = w->src_channels;
    }
    return 0;
}

static wav_t *wav_new(int fd, const uint8_t *mem, uint64_t len, wav_info_t *info)
{
    wav_t *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->fd = fd;
    w->mem = mem;
    w->len = len;
    w->fpos = (uint64_t)-1;
    if (parse(w, info) < 0) {
        int e = errno;
        w->fd = -1;                     // wav_open closes the fd it opened
        wav_close(w);
        errno = e;
        return NULL;
    }
    return w;
}

wav_t *wav_open_mem(const void *buf, size_t len, wav_info_t *info)
{
    if (!buf) { errno = EINVAL; return NULL; }
    return wav_new(-1, buf, len, info);
}

wav_t *wav_open(const char *path, wav_info_t *info)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    off_t end = lseek(fd, 0, SEEK_END);
    if (end < 0) { int e = errno; close(fd); errno = e; return NULL; }
    wav_t *w = wav_new(fd, NULL, (uint64_t)end, info);
    if (!w) { int e = errno; close(fd); errno = e; }
    return w;
}

void wav_close(wav_t *w)
{
    if (!w) return;
    if (w->fd >= 0) close(w->fd);
    free(w);
}

static int16_t sample(const wav_t *w, const uint8_t *p)
{
    switch (w->bits) {
    case 8:  return (int16_t)((int)(p[0] - 128) << 8);
    case 16: return (int16_t)le16(p);
    case 24: return (int16_t)le16(p + 1);
    default:
        if (w->is_float) {
            uint32_t u = le32(p);
            float x;
            memcpy(&x, &u, 4);
            if (!(x == x)) return 0;            // NaN
            if (x > 1.0f) x = 1.0f;
            if (x < -1.0f) x = -1.0f;
            return (int16_t)(x * 32767.0f);     // truncates toward zero
        }
        return (int16_t)le16(p + 2);
    }
}

long wav_read(wav_t *w, int16_t *out, size_t nframes)
{
    long done = 0;
    size_t per_buf = RAW_BUF / (size_t)w->block;
    int sb = w->bits / 8;
    while (nframes > 0 && w->cur < w->frames) {
        size_t n = nframes;
        if (n > w->frames - w->cur) n = w->frames - w->cur;
        if (n > per_buf) n = per_buf;
        const uint8_t *p = src_get(w, w->data_off + (uint64_t)w->cur * (uint64_t)w->block,
                                   n * (size_t)w->block);
        if (!p) {
            if (errno == 0 && done > 0) break;      // the file shrank under us
            if (errno == 0) return 0;
            return done > 0 ? done : -1;
        }
        for (size_t i = 0; i < n; i++, p += w->block)
            for (int c = 0; c < w->out_channels; c++)
                *out++ = sample(w, p + c * sb);
        w->cur += (uint32_t)n;
        done += (long)n;
        nframes -= n;
    }
    return done;
}

int wav_seek(wav_t *w, uint32_t frame)
{
    w->cur = frame > w->frames ? w->frames : frame;
    return 0;
}

uint32_t wav_tell(const wav_t *w) { return w->cur; }
