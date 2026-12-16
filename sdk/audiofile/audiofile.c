#include "audiofile.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mod.h"
#include "mp3.h"
#include "wav.h"
#include "xmfile.h"

struct af {
    af_type_t type;
    wav_t *wav;
    mp3_t *mp3;
    mod_t *mod;
    xmf_t *xm;
};

// Decides the format from the first bytes (up to MOD_HEADER_BYTES).
static int sniff(const unsigned char *h, size_t n, af_type_t *type)
{
    if (n >= 12 && memcmp(h, "RIFF", 4) == 0 && memcmp(h + 8, "WAVE", 4) == 0) {
        *type = AF_WAV;
        return 0;
    }
    if (xmf_sniff(h, n)) {
        *type = AF_XM;
        return 0;
    }
    if (mod_sniff(h, n)) {
        *type = AF_MOD;
        return 0;
    }
    if (n >= 3 && memcmp(h, "ID3", 3) == 0) {
        *type = AF_MP3;
        return 0;
    }
    if (n >= 2 && h[0] == 0xFF && (h[1] & 0xE0) == 0xE0) {
        *type = AF_MP3;
        return 0;
    }
    // A RIFF file that is not WAVE: let the WAV reader give its own error.
    if (n >= 4 && memcmp(h, "RIFF", 4) == 0) {
        *type = AF_WAV;
        return 0;
    }
    errno = EINVAL;
    return -1;
}

static af_t *finish(af_type_t type, wav_t *w, mp3_t *m, mod_t *d, xmf_t *xm, const wav_info_t *wi,
                    const mp3_info_t *mi, const mod_info_t *di, const xmf_info_t *xi, af_info_t *info)
{
    af_t *a = malloc(sizeof *a);
    if (!a) {
        wav_close(w);
        mp3_close(m);
        mod_close(d);
        xmf_close(xm);
        errno = ENOMEM;
        return NULL;
    }
    a->type = type;
    a->wav = w;
    a->mp3 = m;
    a->mod = d;
    a->xm = xm;
    if (info) {
        memset(info, 0, sizeof *info);
        info->type = type;
        if (type == AF_WAV) {
            info->rate = wi->rate;
            info->channels = wi->channels;
            info->frames = wi->frames;
            info->exact = true;
            info->src_bits = wi->src_bits;
            info->src_float = wi->src_float;
            info->src_channels = wi->src_channels;
        } else if (type == AF_XM) {
            info->rate = xi->rate;
            info->channels = xi->channels;
            info->frames = xi->frames;
            info->exact = false;   // a few ms off
            info->mod_channels = xi->xm_channels;
        } else if (type == AF_MOD) {
            info->rate = di->rate;
            info->channels = di->channels;
            info->frames = di->frames;
            info->exact = true;
            info->mod_channels = di->mod_channels;
        } else {
            info->rate = mi->rate;
            info->channels = mi->channels;
            info->frames = mi->frames;
            info->exact = mi->exact;
            info->src_channels = mi->channels;
            info->kbps = mi->kbps;
        }
    }
    return a;
}

static af_t *open_as(af_type_t type, const char *path, const void *buf, size_t len, af_info_t *info)
{
    wav_info_t wi;
    mp3_info_t mi;
    mod_info_t di;
    xmf_info_t xi;
    if (type == AF_WAV) {
        wav_t *w = path ? wav_open(path, &wi) : wav_open_mem(buf, len, &wi);
        return w ? finish(type, w, NULL, NULL, NULL, &wi, NULL, NULL, NULL, info) : NULL;
    }
    if (type == AF_XM) {
        xmf_t *x = path ? xmf_open(path, &xi) : xmf_open_mem(buf, len, &xi);
        return x ? finish(type, NULL, NULL, NULL, x, NULL, NULL, NULL, &xi, info) : NULL;
    }
    if (type == AF_MOD) {
        mod_t *d = path ? mod_open(path, &di) : mod_open_mem(buf, len, &di);
        return d ? finish(type, NULL, NULL, d, NULL, NULL, NULL, &di, NULL, info) : NULL;
    }
    mp3_t *m = path ? mp3_open(path, &mi) : mp3_open_mem(buf, len, &mi);
    return m ? finish(type, NULL, m, NULL, NULL, NULL, &mi, NULL, NULL, info) : NULL;
}

af_t *af_open(const char *path, af_info_t *info)
{
    unsigned char head[MOD_HEADER_BYTES];
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return NULL;
    ssize_t n = 0;
    while (n < (ssize_t)sizeof head) {   // a short read must not hide a MOD signature
        ssize_t r = read(fd, head + n, sizeof head - (size_t)n);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0) {
            if (r < 0)
                n = -1;
            break;
        }
        n += r;
    }
    int err = errno;
    close(fd);
    if (n < 0) {
        errno = err;
        return NULL;
    }
    af_type_t type;
    if (sniff(head, (size_t)n, &type) < 0)
        return NULL;
    return open_as(type, path, NULL, 0, info);
}

af_t *af_open_mem(const void *buf, size_t len, af_info_t *info)
{
    af_type_t type;
    if (!buf || sniff(buf, len < MOD_HEADER_BYTES ? len : MOD_HEADER_BYTES, &type) < 0) {
        if (!buf)
            errno = EINVAL;
        return NULL;
    }
    return open_as(type, NULL, buf, len, info);
}

long af_read(af_t *a, int16_t *out, size_t nframes)
{
    switch (a->type) {
    case AF_WAV: return wav_read(a->wav, out, nframes);
    case AF_MOD: return mod_read(a->mod, out, nframes);
    case AF_XM:  return xmf_read(a->xm, out, nframes);
    default:     return mp3_read(a->mp3, out, nframes);
    }
}

int af_seek(af_t *a, uint32_t frame)
{
    switch (a->type) {
    case AF_WAV: return wav_seek(a->wav, frame);
    case AF_MOD: return mod_seek(a->mod, frame);
    case AF_XM:  return xmf_seek(a->xm, frame);
    default:     return mp3_seek(a->mp3, frame);
    }
}

uint32_t af_tell(const af_t *a)
{
    switch (a->type) {
    case AF_WAV: return wav_tell(a->wav);
    case AF_MOD: return mod_tell(a->mod);
    case AF_XM:  return xmf_tell(a->xm);
    default:     return mp3_tell(a->mp3);
    }
}

void af_close(af_t *a)
{
    if (!a)
        return;
    wav_close(a->wav);
    mp3_close(a->mp3);
    mod_close(a->mod);
    xmf_close(a->xm);
    free(a);
}
