// mp3smoke file: decode an MP3 with minimp3 (sdk/mp3/) and time it (task
// 11.11a). Prints the first frame's format, some samples of a later frame, the
// frame count, the decode time per frame and the real-time factor. Not in the
// battery: rerun it by hand after compiler or clock changes.
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SAMPLE_FRAME 10   // the decoded frame whose samples are printed

static long long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

// Read the whole file into a malloc'd buffer; NULL (and a message) on failure.
static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return NULL;
    }
    unsigned char *buf = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0)
        buf = malloc(n);
    if (buf && fread(buf, 1, n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    if (!buf)
        fprintf(stderr, "mp3smoke: %s: cannot read the file\n", path);
    fclose(f);
    *size = n;
    return buf;
}

// Size of a leading ID3v2 tag (10-byte header, syncsafe size, optional footer), or 0.
static size_t id3v2_size(const unsigned char *p, size_t size)
{
    if (size < 10 || memcmp(p, "ID3", 3) != 0)
        return 0;
    size_t n = 10 + ((size_t)(p[6] & 0x7f) << 21 | (p[7] & 0x7f) << 14 | (p[8] & 0x7f) << 7 | (p[9] & 0x7f));
    if (p[5] & 0x10)
        n += 10;
    return n > size ? size : n;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: mp3smoke file.mp3\n");
        return 2;
    }
    size_t size;
    unsigned char *buf = read_file(argv[1], &size);
    if (!buf)
        return 1;
    // The decoder state and the PCM buffer live on the heap, so the stack
    // measured is what mp3dec_decode_frame itself needs.
    mp3dec_t *dec = malloc(sizeof *dec);
    short *pcm = malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof *pcm);
    if (!dec || !pcm) {
        fprintf(stderr, "mp3smoke: out of memory\n");
        return 1;
    }
    mp3dec_init(dec);

    size_t pos = id3v2_size(buf, size);
    mp3dec_frame_info_t info, first = {0};
    long frames = 0, samples = 0;
    long long t0 = now_us();
    while (pos < size) {
        int n = mp3dec_decode_frame(dec, buf + pos, size - pos, pcm, &info);
        if (info.frame_bytes == 0)
            break;   // no more frames in the data left
        pos += info.frame_bytes;
        if (n == 0)
            continue;   // skipped data, or a frame the bit reservoir can't decode yet
        if (frames == 0) {
            first = info;
            printf("first frame: %d Hz, %d channels, %d kbit/s\n", info.hz, info.channels,
                   info.bitrate_kbps);
        }
        if (frames == SAMPLE_FRAME) {
            // The encoder's delay makes the first frame silent: show a later
            // one, every 12th sample of the first channel (8 of them span about
            // one period of the fixtures' 440 Hz sine).
            printf("frame %d, every 12th sample:", SAMPLE_FRAME);
            for (int i = 0; i < 8 && i * 12 < n; i++)
                printf(" %d", pcm[i * 12 * info.channels]);
            printf("\n");
        }
        frames++;
        samples += n;
    }
    long long us = now_us() - t0;
    if (frames == 0) {
        fprintf(stderr, "mp3smoke: %s: no MP3 frame decoded\n", argv[1]);
        return 1;
    }
    double audio_s = (double)samples / first.hz;
    printf("%ld frames, %ld samples per channel (%.2f s of audio)\n", frames, samples, audio_s);
    printf("decode: %lld us total, %lld us per frame, real-time factor %.1f\n", us, us / frames,
           audio_s / (us / 1e6));
    free(pcm);
    free(dec);
    free(buf);
    return 0;
}
