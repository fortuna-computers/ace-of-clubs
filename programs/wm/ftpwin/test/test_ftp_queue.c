// Host test for ftp_queue.c.
#include <stdio.h>
#include <string.h>

#include "ftp_queue.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void)
{
    fq *q = fq_new();
    CHECK(q != NULL && fq_pending(q) == 0);
    fq_item it;
    CHECK(!fq_take(q, &it));
    CHECK(fq_add(q, FQ_DOWN, "/l/a", "/r/a", 100) == 0);
    CHECK(fq_add(q, FQ_UP, "/l/b", "/r/b", -1) == 0);
    CHECK(fq_add(q, FQ_DOWN, "/l/c", "/r/c", 50) == 0);
    CHECK(fq_pending(q) == 3 && fq_added(q) == 3 && fq_taken(q) == 0 && fq_bytes(q) == 150);
    CHECK(fq_take(q, &it) && it.kind == FQ_DOWN && strcmp(it.local, "/l/a") == 0 && strcmp(it.remote, "/r/a") == 0 && it.size == 100);
    fq_item_free(&it);
    CHECK(fq_taken(q) == 1 && fq_pending(q) == 2);
    CHECK(fq_take(q, &it) && it.kind == FQ_UP && it.size == -1);
    fq_item_free(&it);

    // cancel all: what waits goes, the counts of the batch stay for the summary
    fq_clear(q);
    CHECK(fq_pending(q) == 0 && fq_added(q) == 3 && fq_taken(q) == 2);
    CHECK(!fq_take(q, &it));
    fq_reset(q);
    CHECK(fq_added(q) == 0 && fq_taken(q) == 0 && fq_bytes(q) == 0);

    // a reset with something waiting does nothing; many items grow the array and keep the order
    for (int i = 0; i < 40; i++) {
        char l[16], r[16];
        snprintf(l, sizeof l, "/l/%d", i);
        snprintf(r, sizeof r, "/r/%d", i);
        CHECK(fq_add(q, i % 2 ? FQ_UP : FQ_DOWN, l, r, i) == 0);
        if (i == 20) {   // take some in the middle: the head moves
            for (int k = 0; k < 10; k++) { fq_take(q, &it); fq_item_free(&it); }
        }
    }
    fq_reset(q);
    CHECK(fq_added(q) == 40);
    CHECK(fq_take(q, &it) && strcmp(it.remote, "/r/10") == 0);
    fq_item_free(&it);
    CHECK(fq_pending(q) == 29);
    fq_free(q);
    fq_free(NULL);

    // FQ_OPEN is queued and taken like the rest
    q = fq_new();
    CHECK(fq_add(q, FQ_OPEN, "/tmp/ftpwin/a.txt", "/r/a.txt", 7) == 0);
    CHECK(fq_take(q, &it) && it.kind == FQ_OPEN && strcmp(it.local, "/tmp/ftpwin/a.txt") == 0 && it.size == 7);
    fq_item_free(&it);
    fq_free(q);

    printf("test_ftp_queue: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
