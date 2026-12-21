// Host test for newsrc.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "newsrc.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

static char *slurp(const char *path)
{
    static char buf[4096];
    FILE *f = fopen(path, "r");
    size_t n = f != NULL ? fread(buf, 1, sizeof buf - 1, f) : 0;
    buf[n] = '\0';
    if (f != NULL)
        fclose(f);
    return buf;
}

int main(void)
{
    char dir[] = "/tmp/test_newsrcXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char path[300];
    snprintf(path, sizeof path, "%s/.newsrc", dir);

    // missing file: empty
    newsrc_t nr;
    CHECK(newsrc_load(&nr, path) == 0 && nr.n == 0);
    newsrc_free(&nr);

    // round trip
    const char *text = "a: 1-5,7\nb! 1-3\noptions -n\n\nc:\n";
    write_file(path, text);
    CHECK(newsrc_load(&nr, path) == 0);
    nr_group_t *a = newsrc_find(&nr, "a"), *b = newsrc_find(&nr, "b"), *c = newsrc_find(&nr, "c");
    CHECK(a != NULL && a->subscribed && b != NULL && !b->subscribed && c != NULL && c->subscribed);
    CHECK(newsrc_find(&nr, "options") == NULL && newsrc_find(&nr, "zz") == NULL);
    CHECK(newsrc_is_read(a, 5) && !newsrc_is_read(a, 6) && newsrc_is_read(a, 7) && !newsrc_is_read(a, 8));
    CHECK(newsrc_group_at(&nr, 2) == c && newsrc_group_at(&nr, 3) == NULL);
    CHECK(newsrc_save(&nr, path) == 0);
    CHECK(strcmp(slurp(path), text) == 0 || strcmp(slurp(path), "a: 1-5,7\nb! 1-3\noptions -n\n\nc:\n") == 0);
    char tmp[320];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    CHECK(access(tmp, F_OK) != 0);

    // mark 6 joins 1-7; unmark 3 splits
    CHECK(newsrc_mark(a, 6, true) == 0);
    CHECK(a->n == 1 && a->r[0].lo == 1 && a->r[0].hi == 7);
    CHECK(newsrc_mark(a, 3, false) == 0);
    CHECK(a->n == 2 && a->r[0].hi == 2 && a->r[1].lo == 4 && a->r[1].hi == 7);
    CHECK(newsrc_mark(a, 1, false) == 0 && a->r[0].lo == 2);
    CHECK(newsrc_mark(a, 2, false) == 0 && a->n == 1 && a->r[0].lo == 4);
    CHECK(newsrc_mark(a, 9, true) == 0 && a->n == 2);
    CHECK(newsrc_mark(a, 8, true) == 0 && a->n == 1 && a->r[0].hi == 9);
    CHECK(newsrc_mark(a, 100, false) == 0 && a->n == 1);

    // unread count: low 1 high 10 with 1-7 read is 3
    nr_group_t *b2 = newsrc_find(&nr, "b");
    newsrc_mark_upto(b2, 7);
    CHECK(newsrc_unread(b2, 1, 10) == 3);
    CHECK(newsrc_unread(b2, 5, 10) == 3);
    CHECK(newsrc_unread(b2, 8, 10) == 3);
    CHECK(newsrc_unread(NULL, 3, 10) == 8);
    CHECK(newsrc_unread(b2, 10, 9) == 0);

    // subscribe, unsubscribe, bad names
    CHECK(newsrc_subscribe(&nr, "new.group") != NULL && newsrc_find(&nr, "new.group")->subscribed);
    CHECK(newsrc_subscribe(&nr, "b") == b2 && b2->subscribed);
    newsrc_unsubscribe(&nr, "a");
    CHECK(!newsrc_find(&nr, "a")->subscribed && newsrc_find(&nr, "a")->n == 1);
    newsrc_unsubscribe(&nr, "unknown");
    CHECK(newsrc_subscribe(&nr, "") == NULL && newsrc_subscribe(&nr, "x y") == NULL && newsrc_subscribe(&nr, "x:y") == NULL);
    CHECK(newsrc_save(&nr, path) == 0);
    CHECK(strcmp(slurp(path), "a! 4-9\nb: 1-7\noptions -n\n\nc:\nnew.group:\n") == 0);
    newsrc_free(&nr);

    // malformed ranges are dropped, the rest of the line kept; unsorted input is merged
    write_file(path, "m: 1-3,x,5-4,0,9-,7,8,3-6\nopts -x y: 1\n");
    CHECK(newsrc_load(&nr, path) == 0);
    nr_group_t *m = newsrc_find(&nr, "m");
    CHECK(m != NULL && m->n == 1 && m->r[0].lo == 1 && m->r[0].hi == 8);
    CHECK(newsrc_find(&nr, "opts") == NULL);
    CHECK(newsrc_save(&nr, path) == 0 && strcmp(slurp(path), "m: 1-8\nopts -x y: 1\n") == 0);
    newsrc_free(&nr);

    // mark_upto(low - 1) shortens a saved line
    write_file(path, "g: 1-3,5,8-9\n");
    newsrc_load(&nr, path);
    newsrc_mark_upto(newsrc_find(&nr, "g"), 6);
    newsrc_save(&nr, path);
    CHECK(strcmp(slurp(path), "g: 1-6,8-9\n") == 0);
    newsrc_free(&nr);

    // an unwritable directory fails with an error, the old file stays
    write_file(path, "k: 1\n");
    char bad[400];
    snprintf(bad, sizeof bad, "%s/nodir/.newsrc", dir);
    newsrc_load(&nr, path);
    CHECK(newsrc_save(&nr, bad) == -1);
    newsrc_free(&nr);

    remove(path);
    rmdir(dir);
    printf("test_newsrc: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
