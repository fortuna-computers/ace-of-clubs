// MP3 reader: see mp3.h. Wraps minimp3 (the decoder, one header) with the file
// handling it lacks: tags skipped, the length from a Xing/Info header or an
// estimate, and seek. The file (or memory block) is read through one small
// "source", as in wav.c.
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"
#include "mp3.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define IN_BUF      16384
#define REFILL_BELOW 4096       // more than two of the largest frames
#define PREROLL     3           // frames decoded and lost after a seek
#define FIND_LIMIT  65536       // how far from the data start the first frame may be

struct mp3 {
    int            fd;          // -1 for a memory source
    const uint8_t *mem;
    uint64_t       len, fpos;   // source size; where the file offset is
    uint64_t       start, end;  // the audio data, between the tags
    uint64_t       base;        // the first frame (the Xing frame, if any)
    uint64_t       first;       // the first audio frame
    uint64_t       xbytes;      // Xing byte count (0: none)
    uint8_t        toc[100];
    bool           has_toc;
    uint32_t       frames, cur;
    int            rate, channels, spf;     // spf: samples per MP3 frame
    mp3dec_t       dec;
    uint8_t        in[IN_BUF];
    size_t         ipos, ifill; // unconsumed input is in[ipos..ifill)
    uint64_t       next;        // source offset of in[ifill]
    int16_t        pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    int            pcm_pos, pcm_n;  // undelivered frames: pcm_pos..pcm_n
};

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]; }

// Reads up to n bytes at off. The count (short only at the source's end), or -1 and errno.
static ssize_t src_read(mp3_t *m, uint64_t off, void *dst, size_t n)
{
    if (off >= m->len) return 0;
    if (n > m->len - off) n = (size_t)(m->len - off);
    if (m->mem) { memcpy(dst, m->mem + off, n); return (ssize_t)n; }
    if (m->fpos != off) {
        if (lseek(m->fd, (off_t)off, SEEK_SET) < 0) { m->fpos = (uint64_t)-1; return -1; }
        m->fpos = off;
    }
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(m->fd, (uint8_t *)dst + got, n - got);
        if (r < 0) { if (errno == EINTR) continue; m->fpos = (uint64_t)-1; return -1; }
        if (r == 0) break;
        got += (size_t)r;
    }
    m->fpos = off + got;
    return (ssize_t)got;
}

// Tops the input buffer up from the source, up to m->end. 0, or -1 and errno.
static int fill(mp3_t *m)
{
    size_t avail = m->ifill - m->ipos;
    memmove(m->in, m->in + m->ipos, avail);
    m->ipos = 0;
    m->ifill = avail;
    if (m->next >= m->end) return 0;
    uint64_t want = IN_BUF - avail;
    if (want > m->end - m->next) want = m->end - m->next;
    ssize_t r = src_read(m, m->next, m->in + avail, (size_t)want);
    if (r < 0) return -1;
    m->ifill += (size_t)r;
    m->next += (uint64_t)r;
    if ((uint64_t)r < want) m->end = m->next;   // the source ended early
    return 0;
}

// Source offset of the first unconsumed input byte.
static uint64_t consumed_off(const mp3_t *m) { return m->next - (m->ifill - m->ipos); }

// Points the input at source offset off and resets the decoder.
static int rewind_to(mp3_t *m, uint64_t off)
{
    mp3dec_init(&m->dec);
    m->ipos = m->ifill = 0;
    m->next = off < m->end ? off : m->end;
    m->pcm_pos = m->pcm_n = 0;
    return fill(m);
}

// One decoder call. Returns the frames in m->pcm (>0), 0 when it only skipped
// bytes (call again), -2 at the end of the data, -1 and errno on a read error.
// *frame (optional) points at the MP3 frame's bytes, valid until the next fill.
static int step(mp3_t *m, mp3dec_frame_info_t *fi, const uint8_t **frame)
{
    if (m->ifill - m->ipos < REFILL_BELOW && fill(m) < 0) return -1;
    size_t avail = m->ifill - m->ipos;
    if (avail == 0) return -2;
    size_t at = m->ipos;
    int n = mp3dec_decode_frame(&m->dec, m->in + at, (int)avail, m->pcm, fi);
    if (fi->frame_bytes == 0) {                 // no frame in what we have
        if (m->next >= m->end) { m->ipos = m->ifill; return -2; }
        m->ipos = m->ifill - 4;                 // keep a possible partial header
        return 0;
    }
    m->ipos += (size_t)fi->frame_bytes;
    if (frame) *frame = m->in + at + fi->frame_offset;
    // A change of channel count mid-stream would garble the output: skip it.
    if (n > 0 && fi->channels != m->channels && m->channels != 0) return 0;
    return n;
}

// ID3v2 at the start, ID3v1 and APE at the end: sets start and end.
static int find_range(mp3_t *m)
{
    uint8_t h[32];
    m->start = 0;
    m->end = m->len;
    ssize_t r = src_read(m, 0, h, 10);
    if (r < 0) return -1;
    if (r == 10 && !memcmp(h, "ID3", 3) && h[3] < 0xFF && !((h[6] | h[7] | h[8] | h[9]) & 0x80)) {
        uint64_t size = (uint64_t)h[6] << 21 | h[7] << 14 | h[8] << 7 | h[9];
        m->start = 10 + size + ((h[5] & 0x10) ? 10 : 0);
        if (m->start > m->len) m->start = m->len;
    }
    if (m->end - m->start >= 128) {
        r = src_read(m, m->end - 128, h, 3);
        if (r < 0) return -1;
        if (r == 3 && !memcmp(h, "TAG", 3)) m->end -= 128;
    }
    if (m->end - m->start >= 32) {
        r = src_read(m, m->end - 32, h, 32);
        if (r < 0) return -1;
        if (r == 32 && !memcmp(h, "APETAGEX", 8)) {
            uint64_t size = le32(h + 12);       // the items and this footer
            if (le32(h + 20) & 0x80000000u) size += 32;     // plus a header
            if (size <= m->end - m->start) m->end -= size;
        }
    }
    return 0;
}

// Looks for a Xing/Info header in the first frame (hdr, len bytes).
static void parse_xing(mp3_t *m, const uint8_t *hdr, int len, const mp3dec_frame_info_t *fi,
                       mp3_info_t *info, bool *is_xing, uint32_t *count)
{
    bool mpeg1 = ((hdr[1] >> 3) & 3) == 3;
    bool mono = (hdr[3] >> 6) == 3;
    int off = 4 + ((hdr[1] & 1) ? 0 : 2) + (mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17));
    *is_xing = false;
    *count = 0;
    if (len < off + 8 || (memcmp(hdr + off, "Xing", 4) && memcmp(hdr + off, "Info", 4))) return;
    *is_xing = true;
    info->vbr = hdr[off] == 'X';
    uint32_t flags = be32(hdr + off + 4);
    const uint8_t *q = hdr + off + 8, *stop = hdr + len;
    if ((flags & 1) && q + 4 <= stop) { *count = be32(q); q += 4; }
    if ((flags & 2) && q + 4 <= stop) { m->xbytes = be32(q); q += 4; }
    if ((flags & 4) && q + 100 <= stop) { memcpy(m->toc, q, 100); m->has_toc = true; }
    (void)fi;
}

static int parse(mp3_t *m, mp3_info_t *out)
{
    mp3_info_t info = {0};
    if (find_range(m) < 0) return -1;
    if (rewind_to(m, m->start) < 0) return -1;

    mp3dec_frame_info_t fi;
    const uint8_t *frame = NULL;
    uint8_t hdr[4];
    int code;
    for (;;) {
        if (consumed_off(m) - m->start > FIND_LIMIT) { errno = EINVAL; return -1; }
        uint64_t before = consumed_off(m);
        code = step(m, &fi, &frame);
        if (code < 0) { if (code == -2) errno = EINVAL; return -1; }
        if (code > 0) { m->base = before + fi.frame_offset; break; }
    }
    // Layer III only (MINIMP3_ONLY_MP3), so any decoded frame is one.
    memcpy(hdr, frame, 4);
    m->rate = fi.hz;
    m->channels = fi.channels;
    info.rate = (uint32_t)fi.hz;
    info.channels = fi.channels;
    info.kbps = fi.bitrate_kbps;
    int spf = ((hdr[1] >> 3) & 3) == 3 ? 1152 : 576;
    m->spf = spf;

    bool is_xing;
    uint32_t count;
    parse_xing(m, frame, fi.frame_bytes - fi.frame_offset, &fi, &info, &is_xing, &count);
    m->first = is_xing ? m->base + (uint64_t)(fi.frame_bytes - fi.frame_offset) : m->base;

    if (is_xing && count > 0) {
        info.exact = true;
        info.frames = count * (uint32_t)spf;
        uint64_t xframe = m->first - m->base;      // the count leaves the Xing frame out
        if (m->xbytes > xframe && info.frames)
            info.kbps = (int)(((m->xbytes - xframe) * 8 * (uint64_t)m->rate / info.frames + 500) / 1000);
    } else if (info.kbps > 0) {
        info.frames = (uint32_t)((m->end - m->first) * 8 * (uint64_t)m->rate / ((uint64_t)info.kbps * 1000));
    } else {
        info.frames = (uint32_t)((m->end - m->first) / (uint64_t)(fi.frame_bytes - fi.frame_offset)) * (uint32_t)spf;
    }
    m->frames = info.frames;
    if (rewind_to(m, m->first) < 0) return -1;
    if (out) *out = info;
    return 0;
}

static mp3_t *mp3_new(int fd, const uint8_t *mem, uint64_t len, mp3_info_t *info)
{
    mp3_t *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->fd = fd;
    m->mem = mem;
    m->len = len;
    m->fpos = (uint64_t)-1;
    if (parse(m, info) < 0) {
        int e = errno;
        m->fd = -1;                     // mp3_open closes the fd it opened
        mp3_close(m);
        errno = e;
        return NULL;
    }
    return m;
}

mp3_t *mp3_open_mem(const void *buf, size_t len, mp3_info_t *info)
{
    if (!buf) { errno = EINVAL; return NULL; }
    return mp3_new(-1, buf, len, info);
}

mp3_t *mp3_open(const char *path, mp3_info_t *info)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    off_t end = lseek(fd, 0, SEEK_END);
    if (end < 0) { int e = errno; close(fd); errno = e; return NULL; }
    mp3_t *m = mp3_new(fd, NULL, (uint64_t)end, info);
    if (!m) { int e = errno; close(fd); errno = e; }
    return m;
}

void mp3_close(mp3_t *m)
{
    if (!m) return;
    if (m->fd >= 0) close(m->fd);
    free(m);
}

long mp3_read(mp3_t *m, int16_t *out, size_t nframes)
{
    long done = 0;
    while (nframes > 0) {
        if (m->pcm_pos >= m->pcm_n) {
            mp3dec_frame_info_t fi;
            int n = step(m, &fi, NULL);
            if (n == -2) break;
            if (n < 0) return done > 0 ? done : -1;
            if (n == 0) continue;
            m->pcm_pos = 0;
            m->pcm_n = n;
        }
        size_t n = (size_t)(m->pcm_n - m->pcm_pos);
        if (n > nframes) n = nframes;
        memcpy(out, m->pcm + m->pcm_pos * m->channels, n * (size_t)m->channels * sizeof(int16_t));
        out += n * (size_t)m->channels;
        m->pcm_pos += (int)n;
        m->cur += (uint32_t)n;
        done += (long)n;
        nframes -= n;
    }
    return done;
}

// The source offset to start decoding for a target frame (< m->frames).
static uint64_t seek_byte(const mp3_t *m, uint32_t frame)
{
    if (m->has_toc) {
        // t: position in 1/256 of a table step; the table maps percent to
        // 1/256 of the byte count, interpolated linearly between entries.
        uint64_t t = (uint64_t)frame * 100 * 256 / m->frames;
        unsigned i = (unsigned)(t >> 8), f = (unsigned)(t & 255);
        int a = m->toc[i], b = i < 99 ? m->toc[i + 1] : 256;
        uint64_t v = (uint64_t)(a * 256 + (b - a) * (int)f);    // of 65536
        uint64_t total = m->xbytes ? m->xbytes : m->end - m->base;
        return m->base + total * v / 65536;
    }
    return m->first + (m->end - m->first) * frame / m->frames;
}

int mp3_seek(mp3_t *m, uint32_t frame)
{
    if (frame > m->frames) frame = m->frames;
    if (frame == 0 || m->frames == 0) {
        if (rewind_to(m, m->first) < 0) return -1;
        m->cur = 0;
        return 0;
    }
    if (frame == m->frames) {
        m->ipos = m->ifill = 0;
        m->next = m->end;
        m->pcm_pos = m->pcm_n = 0;
        m->cur = frame;
        return 0;
    }
    // The first frames after a jump lack their bit reservoir and decode to
    // nothing (minimp3 returns 0 samples): start PREROLL frames' worth of bytes
    // early, so the first frame that does decode is near the target.
    uint64_t at = seek_byte(m, frame);
    uint64_t pre = PREROLL * (m->end - m->first) * (uint64_t)m->spf / m->frames;
    at = at > m->first + pre ? at - pre : m->first;
    if (rewind_to(m, at) < 0) return -1;
    mp3dec_frame_info_t fi;
    int n;
    do n = step(m, &fi, NULL); while (n == 0);
    if (n == -1) return -1;
    m->pcm_pos = 0;
    m->pcm_n = n > 0 ? n : 0;          // -2: the end; the next read gives 0
    m->cur = frame;
    return 0;
}

uint32_t mp3_tell(const mp3_t *m) { return m->cur; }
