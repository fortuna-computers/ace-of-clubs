// Host test for threads.c.
#include <stdio.h>
#include <string.h>

#include "threads.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void)
{
    // dates
    CHECK(threads_parse_date("Tue, 2 Jan 1990 10:20:30 GMT") == 631275630);
    CHECK(threads_parse_date("2 Jan 1990 10:20 +0200") == 631275630 - 30 - 7200);
    CHECK(threads_parse_date("Tue, 02 Jan 90 10:20:30 -0500 (EST)") == 631275630 + 18000);
    CHECK(threads_parse_date("Tue, 2 Jan 1990 10:20:30 PST") == 631275630 + 28800);
    CHECK(threads_parse_date("Tue, 2 Jan 1990 10:20:30 UT") == 631275630);
    CHECK(threads_parse_date("Wed, 1 Jan 2025 00:00:00 +0000") == 1735689600);
    CHECK(threads_parse_date("garbage") == 0 && threads_parse_date("") == 0);
    CHECK(threads_parse_date("1 Foo 2024 10:00:00") == 0);

    // reply chain A <- B <- C, plus an unrelated D (newest) and E (oldest)
    thr_in_t in[] = {
        { "<a@x>", "", 100 },
        { "<b@x>", "<a@x>", 200 },
        { "<c@x>", "<a@x> <b@x>", 300 },
        { "<d@x>", "", 1000 },
        { "<e@x>", "", 50 },
    };
    int parent[5];
    thr_row_t rows[5];
    CHECK(threads_build(in, 5, parent, rows) == 0);
    CHECK(parent[0] == -1 && parent[1] == 0 && parent[2] == 1 && parent[3] == -1 && parent[4] == -1);
    // roots newest thread first: D(1000), A's thread (300), E(50)
    CHECK(rows[0].idx == 3 && rows[0].depth == 0);
    CHECK(rows[1].idx == 0 && rows[1].depth == 0);
    CHECK(rows[2].idx == 1 && rows[2].depth == 1);
    CHECK(rows[3].idx == 2 && rows[3].depth == 2);
    CHECK(rows[4].idx == 4 && rows[4].depth == 0);

    // unknown id first, B last -> B; only the grandparent present -> grandparent
    thr_in_t in2[] = {
        { "<a@x>", "", 100 },
        { "<b@x>", "<a@x>", 200 },
        { "<c@x>", "<zzz@x> <a@x> <b@x>", 300 },
        { "<d@x>", "<a@x> <gone@x> <b@x> <gone2@x>", 400 },
        { "<e@x>", "<a@x> <gone@x>", 150 },
    };
    int p2[5];
    thr_row_t r2[5];
    CHECK(threads_build(in2, 5, p2, r2) == 0);
    CHECK(p2[2] == 1 && p2[3] == 1 && p2[4] == 0);
    // children oldest first: under A: B(200), E(150) -> E, B; under B: C(300), D(400)
    CHECK(r2[0].idx == 0 && r2[1].idx == 4 && r2[2].idx == 1 && r2[3].idx == 2 && r2[4].idx == 3);
    CHECK(r2[1].depth == 1 && r2[3].depth == 2);

    // a cycle: both roots; an article that names itself
    thr_in_t in3[] = {
        { "<p@x>", "<q@x>", 10 },
        { "<q@x>", "<p@x>", 20 },
        { "<s@x>", "<s@x>", 5 },
        { "<t@x>", "<p@x>", 30 },
    };
    int p3[4];
    thr_row_t r3[4];
    CHECK(threads_build(in3, 4, p3, r3) == 0);
    CHECK(p3[0] == -1 && p3[1] == -1 && p3[2] == -1 && p3[3] == 0);
    int seen[4] = { 0 };
    for (int i = 0; i < 4; i++)
        seen[r3[i].idx]++;
    CHECK(seen[0] == 1 && seen[1] == 1 && seen[2] == 1 && seen[3] == 1);

    // duplicate ids: the first one is the parent; a missing id never matches
    thr_in_t in4[] = {
        { "<d@x>", "", 1 },
        { "<d@x>", "", 2 },
        { "", "<d@x>", 3 },
        { "", "", 4 },
    };
    int p4[4];
    thr_row_t r4[4];
    CHECK(threads_build(in4, 4, p4, r4) == 0);
    CHECK(p4[2] == 0 && p4[3] == -1 && p4[1] == -1);

    CHECK(threads_build(in4, 0, p4, r4) == 0);

    // a long chain does not overflow anything
    enum { N = 3000 };
    static thr_in_t big[N];
    static char ids[N][24], refs[N][24];
    static int pb[N];
    static thr_row_t rb[N];
    for (int i = 0; i < N; i++) {
        snprintf(ids[i], sizeof ids[i], "<%d@x>", i);
        snprintf(refs[i], sizeof refs[i], i > 0 ? "<%d@x>" : "", i - 1);
        big[i] = (thr_in_t){ ids[i], refs[i], 1000 + i };
    }
    CHECK(threads_build(big, N, pb, rb) == 0);
    CHECK(rb[N - 1].idx == N - 1 && rb[N - 1].depth == N - 1);

    printf("test_threads: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
