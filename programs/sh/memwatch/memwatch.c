// memwatch: show the free memory, or log it to a file over days (task 16.52).
//
//   memwatch                    one line: both heaps and the process count
//   memwatch -l FILE [-i SECS]  append a CSV line every SECS (default 60) until killed
//
// CSV columns: uptime_s,int_free,int_largest,int_min,psram_free,nprocs. When the
// largest internal block falls under 24 KB (a task stack needs one block), the
// process list is appended too, as "# pid name int_bytes psram_bytes" lines, so the
// log says who was running when RAM got tight. Few buffers on purpose: it runs for days.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <ace/mem.h>
#include <ace/proc.h>

#define TIGHT_LARGEST (24u * 1024u)
#define DEFAULT_INTERVAL 60
#define MAX_PROCS 16

static int usage(void)
{
    fprintf(stderr, "usage: memwatch [-l FILE [-i SECONDS]]\n");
    return 2;
}

static long uptime_s(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return -1;
    return (long)ts.tv_sec;
}

static int show(void)
{
    ace_mem_info_t m;
    ace_proc_info_t p[MAX_PROCS];
    if (ace_mem_info(&m) != 0) {
        fprintf(stderr, "memwatch: %s\n", strerror(errno));
        return 1;
    }
    int n = ace_proc_list(p, MAX_PROCS);
    printf("internal free=%zu largest=%zu min=%zu total=%zu psram free=%zu largest=%zu procs=%d\n",
           m.internal.free, m.internal.largest, m.internal.min_free, m.internal.total,
           m.psram.free, m.psram.largest, n < 0 ? 0 : n);
    return 0;
}

// One sample appended to f. Returns 0, or 1 when the memory or the file failed.
static int log_one(FILE *f)
{
    ace_mem_info_t m;
    ace_proc_info_t p[MAX_PROCS];
    if (ace_mem_info(&m) != 0) {
        fprintf(stderr, "memwatch: %s\n", strerror(errno));
        return 1;
    }
    int n = ace_proc_list(p, MAX_PROCS);
    if (n < 0)
        n = 0;
    fprintf(f, "%ld,%zu,%zu,%zu,%zu,%d\n", uptime_s(), m.internal.free, m.internal.largest,
            m.internal.min_free, m.psram.free, n);
    if (m.internal.largest < TIGHT_LARGEST) {
        for (int i = 0; i < n; i++)
            fprintf(f, "# %d %s %zu %zu\n", p[i].pid, p[i].name, p[i].mem_fast, p[i].mem_psram);
    }
    if (fflush(f) != 0 || ferror(f)) {
        fprintf(stderr, "memwatch: write failed: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

static int log_loop(const char *path, int interval)
{
    FILE *f = fopen(path, "a");
    if (f == NULL) {
        fprintf(stderr, "memwatch: %s: %s\n", path, strerror(errno));
        return 1;
    }
    if (ftell(f) == 0)
        fprintf(f, "# uptime_s,int_free,int_largest,int_min,psram_free,nprocs\n");
    for (;;) {
        if (log_one(f) != 0)
            return 1;
        sleep((unsigned)interval);
    }
}

int main(int argc, char **argv)
{
    if (argc == 1)
        return show();
    const char *file = NULL;
    int interval = DEFAULT_INTERVAL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) {
            file = argv[++i];
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            char *end;
            long v = strtol(argv[++i], &end, 10);
            if (*end != '\0' || v < 1 || v > 86400) {
                fprintf(stderr, "memwatch: bad interval \"%s\" (1-86400)\n", argv[i]);
                return 2;
            }
            interval = (int)v;
        } else {
            return usage();
        }
    }
    if (file == NULL)
        return usage();
    return log_loop(file, interval);
}
