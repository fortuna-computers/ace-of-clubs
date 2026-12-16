// XM reader: see xmfile.h. Wraps libxm (README.ace).
#include "xmfile.h"
#include "xm_config.h"
#include "xm.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SCAN_RATE   1000    // length and seek play the song at this rate, silently
#define MAX_FRAMES  ((uint32_t)XMF_RATE * 3600)   // a song longer than this is refused
#define FULL_HEADER_BYTES (60 + 276)   // the fixed part: the order table is 256 bytes
#define BLOCK       256     // frames generated and converted at a time

struct xmf {
    xm_context_t *ctx;      // libxm's pool (8-aligned) inside raw
    void         *raw;
    uint32_t      frames, pos;
    float         scratch[2 * BLOCK];
};

int xmf_sniff(const void *header, size_t len)
{
    const uint8_t *h = header;
    return len >= XMF_HEADER_BYTES && memcmp(h, "Extended Module: ", 17) == 0
           && h[37] == 0x1A && h[58] == 0x04 && h[59] == 0x01;
}

// Plays the song from the start at SCAN_RATE until it loops, counting frames,
// then rewinds. Returns the length in frames at XMF_RATE, or 0 if the song does
// not end within an hour.
static uint32_t measure(xm_context_t *ctx)
{
    float one[2];
    uint64_t scan = 0;
    xm_set_sample_rate(ctx, SCAN_RATE);
    xm_set_max_loop_count(ctx, 1);
    for (;;) {
        xm_generate_samples(ctx, one, 1);
        if (xm_get_loop_count(ctx) > 0)
            break;   // that frame was the first of the repeat: not counted
        if (++scan >= (uint64_t)3600 * SCAN_RATE)
            return 0;
    }
    xm_reset_context(ctx);
    xm_set_sample_rate(ctx, XMF_RATE);
    xm_set_max_loop_count(ctx, 1);
    return (uint32_t)(scan * XMF_RATE / SCAN_RATE);
}

// Loads data (not kept) into a new xmf_t and measures it.
static xmf_t *start(const uint8_t *data, size_t len, xmf_info_t *info)
{
    int err = EINVAL;
    xmf_t *x = NULL;
    void *raw = NULL;
    xm_prescan_data_t *p = malloc(XM_PRESCAN_DATA_SIZE);
    if (!p) { err = ENOMEM; goto fail; }
    // A cut header reads as zeros, and a default BPM of 0 divides by zero in libxm
    // (a fault on this CPU): refuse both. Offsets: 60 + header size's 4 bytes + 14.
    if (!xmf_sniff(data, len) || len < FULL_HEADER_BYTES || (data[78] == 0 && data[79] == 0)
        || !xm_prescan_module((const char *)data, (uint32_t)len, p))
        goto fail;
    raw = malloc((size_t)xm_size_for_context(p) + 8);   // no aligned_alloc in the ABI
    x = calloc(1, sizeof *x);
    if (!raw || !x) { err = ENOMEM; goto fail; }
    x->raw = raw;
    x->ctx = xm_create_context((char *)(((uintptr_t)raw + 7) & ~(uintptr_t)7), p, (const char *)data,
                               (uint32_t)len);
    raw = NULL;
    free(p);
    p = NULL;

    x->frames = measure(x->ctx);
    if (x->frames == 0) goto fail;
    if (info) {
        const char *name = xm_get_module_name(x->ctx);
        size_t n = name ? strnlen(name, sizeof info->title - 1) : 0;
        while (n > 0 && name[n - 1] == ' ') n--;
        memcpy(info->title, name, n);
        info->title[n] = 0;
        info->rate = XMF_RATE;
        info->channels = 2;
        info->frames = x->frames;
        info->xm_channels = xm_get_number_of_channels(x->ctx);
    }
    return x;
fail:
    free(p);
    free(raw);
    if (x) { free(x->raw); free(x); }
    errno = err;
    return NULL;
}

xmf_t *xmf_open_mem(const void *buf, size_t len, xmf_info_t *info)
{
    if (len > XMF_MAX_BYTES) { errno = EFBIG; return NULL; }
    return start(buf, len, info);
}

xmf_t *xmf_open(const char *path, xmf_info_t *info)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    off_t size = lseek(fd, 0, SEEK_END);
    int err = EINVAL;
    uint8_t *data = NULL;
    if (size < 0 || lseek(fd, 0, SEEK_SET) < 0) { err = errno; goto fail; }
    if ((uint64_t)size > XMF_MAX_BYTES) { err = EFBIG; goto fail; }
    if (size < XMF_HEADER_BYTES) goto fail;
    data = malloc((size_t)size);
    if (!data) { err = ENOMEM; goto fail; }
    size_t got = 0;
    while (got < (size_t)size) {
        ssize_t r = read(fd, data + got, (size_t)size - got);
        if (r < 0) { if (errno == EINTR) continue; err = errno; goto fail; }
        if (r == 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (got < (size_t)size) { free(data); errno = EINVAL; return NULL; }
    xmf_t *x = start(data, got, info);
    int e = errno;
    free(data);
    errno = e;
    return x;
fail:
    close(fd);
    free(data);
    errno = err;
    return NULL;
}

static int16_t to_s16(float v)
{
    v *= 32767.f;
    if (v > 32767.f) return 32767;
    if (v < -32768.f) return -32768;
    return (int16_t)(v < 0 ? v - .5f : v + .5f);
}

long xmf_read(xmf_t *x, int16_t *out, size_t nframes)
{
    uint32_t left = x->frames - x->pos;
    size_t n = nframes < left ? nframes : left, done = 0;
    while (done < n) {
        size_t b = n - done < BLOCK ? n - done : BLOCK;
        xm_generate_samples(x->ctx, x->scratch, (uint16_t)b);
        for (size_t i = 0; i < 2 * b; i++)
            out[2 * done + i] = to_s16(x->scratch[i]);
        done += b;
    }
    x->pos += (uint32_t)done;
    return (long)done;
}

int xmf_seek(xmf_t *x, uint32_t frame)
{
    if (frame > x->frames) frame = x->frames;
    uint64_t scan = (uint64_t)frame * SCAN_RATE / XMF_RATE;
    float one[2];
    xm_reset_context(x->ctx);
    xm_set_max_loop_count(x->ctx, 1);
    xm_set_sample_rate(x->ctx, SCAN_RATE);
    for (uint64_t i = 0; i < scan; i++)
        xm_generate_samples(x->ctx, one, 1);
    xm_set_sample_rate(x->ctx, XMF_RATE);
    x->pos = frame;
    return 0;
}

uint32_t xmf_tell(const xmf_t *x) { return x->pos; }

void xmf_close(xmf_t *x)
{
    if (!x) return;
    free(x->raw);
    free(x);
}
