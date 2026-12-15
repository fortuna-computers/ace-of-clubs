#include "audiofile.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mp3.h"
#include "wav.h"

struct af {
    af_type_t type;
    wav_t *wav;
    mp3_t *mp3;
};

// Decides the format from the first bytes (at least 12 when available).
static int sniff(const unsigned char *h, size_t n, af_type_t *type)
{
    if (n >= 12 && memcmp(h, "RIFF", 4) == 0 && memcmp(h + 8, "WAVE", 4) == 0) {
        *type = AF_WAV;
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

static af_t *finish(af_type_t type, wav_t *w, mp3_t *m, const wav_info_t *wi, const mp3_info_t *mi,
                    af_info_t *info)
{
    af_t *a = malloc(sizeof *a);
    if (!a) {
        wav_close(w);
        mp3_close(m);
        errno = ENOMEM;
        return NULL;
    }
    a->type = type;
    a->wav = w;
    a->mp3 = m;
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
    if (type == AF_WAV) {
        wav_t *w = path ? wav_open(path, &wi) : wav_open_mem(buf, len, &wi);
        return w ? finish(type, w, NULL, &wi, NULL, info) : NULL;
    }
    mp3_t *m = path ? mp3_open(path, &mi) : mp3_open_mem(buf, len, &mi);
    return m ? finish(type, NULL, m, NULL, &mi, info) : NULL;
}

af_t *af_open(const char *path, af_info_t *info)
{
    unsigned char head[12];
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return NULL;
    ssize_t n = read(fd, head, sizeof head);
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
    if (!buf || sniff(buf, len < 12 ? len : 12, &type) < 0) {
        if (!buf)
            errno = EINVAL;
        return NULL;
    }
    return open_as(type, NULL, buf, len, info);
}

long af_read(af_t *a, int16_t *out, size_t nframes)
{
    return a->type == AF_WAV ? wav_read(a->wav, out, nframes) : mp3_read(a->mp3, out, nframes);
}

int af_seek(af_t *a, uint32_t frame)
{
    return a->type == AF_WAV ? wav_seek(a->wav, frame) : mp3_seek(a->mp3, frame);
}

uint32_t af_tell(const af_t *a)
{
    return a->type == AF_WAV ? wav_tell(a->wav) : mp3_tell(a->mp3);
}

void af_close(af_t *a)
{
    if (!a)
        return;
    wav_close(a->wav);
    mp3_close(a->mp3);
    free(a);
}
