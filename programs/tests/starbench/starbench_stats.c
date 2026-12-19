#include "starbench_stats.h"

#include <stdlib.h>
#include <string.h>

static const int gap_limit_ms[SB_GAP_BUCKETS - 1] = { 20, 36, 60, 110 };

// A decimal in [lo, hi], or -1.
static int number(const char *s, int lo, int hi)
{
    if (!s || !*s)
        return -1;
    char *end;
    long v = strtol(s, &end, 10);
    if (*end || v < lo || v > hi)
        return -1;
    return (int)v;
}

int sb_parse_args(int argc, char **argv, sb_args *out)
{
    out->stars = SB_STARS_MAX;
    out->seconds = 5;
    for (int i = 1; i < argc; i++) {
        int *field;
        int hi;
        if (strcmp(argv[i], "-n") == 0) {
            field = &out->stars;
            hi = SB_STARS_MAX;
        } else if (strcmp(argv[i], "-s") == 0) {
            field = &out->seconds;
            hi = SB_SECONDS_MAX;
        } else {
            return -1;
        }
        if (i + 1 >= argc)
            return -1;
        int v = number(argv[++i], field == &out->seconds ? 1 : 0, hi);
        if (v < 0)
            return -1;
        *field = v;
    }
    return 0;
}

void sb_stats_init(sb_stats *s)
{
    memset(s, 0, sizeof *s);
}

void sb_on_update(sb_stats *s)
{
    s->updates++;
    s->pending_updates++;
}

int sb_gap_bucket(int64_t gap_us)
{
    for (int i = 0; i < SB_GAP_BUCKETS - 1; i++)
        if (gap_us <= (int64_t)gap_limit_ms[i] * 1000)
            return i;
    return SB_GAP_BUCKETS - 1;
}

void sb_on_draw(sb_stats *s, int64_t now_us, uint32_t bytes)
{
    if (s->frames == 0) {
        s->first_us = now_us;
    } else {
        int64_t gap = now_us - s->last_us;
        s->gap[sb_gap_bucket(gap)]++;
        if (gap > s->gap_max_us)
            s->gap_max_us = gap;
        uint32_t u = s->pending_updates;
        s->upf[u > SB_UPF_MAX ? SB_UPF_MAX : u]++;
    }
    s->pending_updates = 0;
    s->last_us = now_us;
    s->frames++;
    s->bytes += bytes;
}

void sb_report(FILE *f, const sb_stats *s, const sb_args *a, int game_fps)
{
    int64_t span_us = s->frames > 1 ? s->last_us - s->first_us : 0;
    uint32_t span_ms = (uint32_t)(span_us / 1000);
    // Frames per second over the measured span: the gaps between the frames.
    double fps = span_us > 0 ? (double)(s->frames - 1) * 1e6 / (double)span_us : 0.0;
    uint32_t per_frame = s->frames ? (uint32_t)(s->bytes / s->frames) : 0;
    fprintf(f, "starbench: %d stars, %u ms, ~%u bytes/frame\n", a->stars, (unsigned)span_ms,
            (unsigned)per_frame);
    fprintf(f, "frames %u (%.1f fps), updates %u, game_fps %d\n", (unsigned)s->frames, fps,
            (unsigned)s->updates, game_fps);
    fprintf(f, "gaps ms: <=20 %u, <=36 %u, <=60 %u, <=110 %u, >110 %u, max %u\n",
            (unsigned)s->gap[0], (unsigned)s->gap[1], (unsigned)s->gap[2], (unsigned)s->gap[3],
            (unsigned)s->gap[4], (unsigned)(s->gap_max_us / 1000));
    fprintf(f, "updates/frame: 0 %u, 1 %u, 2 %u, 3 %u, 4+ %u\n", (unsigned)s->upf[0],
            (unsigned)s->upf[1], (unsigned)s->upf[2], (unsigned)s->upf[3], (unsigned)s->upf[4]);
}
