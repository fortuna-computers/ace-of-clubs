// xmsmoke file.xm [seconds]: load an XM with libxm (sdk/xm/) and time it (task
// 16.39c). Prints the open time (it includes the length scan), the song's
// length and channels, then generates `seconds` (default 10) of audio and
// reports the time per 256-frame block against its 5.8 ms of real time, the
// worst block, the peak sample and the heap used. Not in the battery: rerun it
// by hand after compiler or clock changes.
#include "xmfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define BLOCK 256

static long long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: xmsmoke file.xm [seconds]\n");
        return 2;
    }
    long seconds = argc == 3 ? atol(argv[2]) : 10;
    xmf_info_t info;
    long long t0 = now_us();
    xmf_t *x = xmf_open(argv[1], &info);
    long long open_us = now_us() - t0;
    if (!x) {
        perror(argv[1]);
        return 1;
    }
    printf("\"%s\": %d channels, %u frames (%.1f s), open %lld ms\n", info.title,
           info.xm_channels, (unsigned)info.frames, (double)info.frames / XMF_RATE, open_us / 1000);

    static int16_t buf[2 * BLOCK];
    long long total = 0, worst = 0;
    long blocks = 0, want = seconds * XMF_RATE / BLOCK;
    int peak = 0;
    while (blocks < want) {
        long long t = now_us();
        long n = xmf_read(x, buf, BLOCK);
        long long us = now_us() - t;
        if (n <= 0)
            break;
        total += us;
        if (us > worst)
            worst = us;
        blocks++;
        for (long i = 0; i < 2 * n; i++) {
            int v = buf[i] < 0 ? -buf[i] : buf[i];
            if (v > peak)
                peak = v;
        }
    }
    if (blocks == 0) {
        fprintf(stderr, "xmsmoke: nothing generated\n");
        return 1;
    }
    double real_us = 1e6 * BLOCK / XMF_RATE;
    printf("%ld blocks: %lld us per block (%.0f%% of %.0f us), worst %lld us, peak %d\n", blocks,
           total / blocks, 100.0 * (total / blocks) / real_us, real_us, worst, peak);
    long long s0 = now_us();
    xmf_seek(x, info.frames / 2);
    printf("seek to the middle: %lld ms\n", (now_us() - s0) / 1000);
    xmf_close(x);
    return 0;
}
