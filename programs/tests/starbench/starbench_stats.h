// starbench's arguments and frame statistics (task 16.63a). Pure, no I/O
// besides the report's FILE *, so make test covers it.
#pragma once

#include <stdint.h>
#include <stdio.h>

#define SB_STARS_MAX 200
#define SB_SECONDS_MAX 60
#define SB_GAP_BUCKETS 5        // <=20, <=36, <=60, <=110, >110 ms
#define SB_UPF_MAX 4            // updates per frame 0..4 (4 = GCLOCK_MAX_STEPS)

typedef struct {
    int stars;                  // 0..SB_STARS_MAX
    int seconds;                // 1..SB_SECONDS_MAX
} sb_args;

typedef struct {
    uint32_t frames;            // draw calls
    uint32_t updates;           // update calls
    uint64_t bytes;             // bytes asked for, all frames
    int64_t first_us, last_us;  // times of the first and last draw
    uint32_t pending_updates;   // updates since the last draw
    uint32_t gap[SB_GAP_BUCKETS];
    int64_t gap_max_us;
    uint32_t upf[SB_UPF_MAX + 1];   // the last one counts SB_UPF_MAX and more
} sb_stats;

// Parse "[-n STARS] [-s SECONDS]" (argv[0] is the program). 0, or -1 on a bad
// argument (the caller prints the usage).
int sb_parse_args(int argc, char **argv, sb_args *out);

void sb_stats_init(sb_stats *s);
void sb_on_update(sb_stats *s);
// A draw at now_us that asked for bytes bytes. Gaps and updates per frame are
// counted from the second draw on (between consecutive draws).
void sb_on_draw(sb_stats *s, int64_t now_us, uint32_t bytes);
// The gap bucket of a gap in microseconds.
int sb_gap_bucket(int64_t gap_us);
// The report block (see the plan's format); game_fps as the library said.
void sb_report(FILE *f, const sb_stats *s, const sb_args *a, int game_fps);
