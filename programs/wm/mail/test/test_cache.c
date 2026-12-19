// Host test for cache.c: the mail client's header cache.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cache.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char root[128];

static void put(cache_msg_t *m, uint32_t uid, uint32_t flags, const char *from, const char *subj)
{
    memset(m, 0, sizeof *m);
    m->uid = uid;
    m->flags = flags;
    m->date = 1700000000 + uid;
    snprintf(m->from, sizeof m->from, "%s", from);
    snprintf(m->subject, sizeof m->subject, "%s", subj);
}

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

static void test_path(void)
{
    char p[256];
    CHECK(cache_path(p, sizeof p, "/sd/var/mail", "me@gmail.com", "INBOX") == 0);
    CHECK(strcmp(p, "/sd/var/mail/me@gmail.com/INBOX.idx") == 0);
    CHECK(cache_path(p, sizeof p, "/r", "u", "[Gmail]/Sent Mail") == 0);
    CHECK(strcmp(p, "/r/u/%5BGmail%5D%2FSent%20Mail.idx") == 0);
    CHECK(cache_path(p, sizeof p, "/r", "u", "../x") == 0);
    CHECK(strcmp(p, "/r/u/%2E.%2Fx.idx") == 0);
    CHECK(cache_path(p, sizeof p, "/r", "a/b", "f") == 0 && strcmp(p, "/r/a%2Fb/f.idx") == 0);
    CHECK(cache_path(p, sizeof p, "/r", "", "f") == -1 && errno == EINVAL);
    CHECK(cache_path(p, sizeof p, "/r", "u", "") == -1 && errno == EINVAL);
    CHECK(cache_path(p, 12, "/r", "user", "folder") == -1 && errno == ENAMETOOLONG);
    CHECK(cache_path(p, 20, "/r", "u", "folder") == 0);   // "/r/u/folder.idx" + NUL = 16
    CHECK(cache_path(p, 15, "/r", "u", "folder") == -1);
}

static void test_roundtrip(void)
{
    char path[256];
    snprintf(path, sizeof path, "%s/rt/u/INBOX.idx", root);   // directories do not exist yet
    cache_t c = { 0 }, d;
    cache_reset(&c, 77);
    cache_msg_t m[3];
    put(&m[0], 5, 1, "Ann <ann@b.com>", "Hello");
    put(&m[1], 9, 5, "Bob", "Tab\there\nand line");
    put(&m[2], 7, 0, "Çé ü", "Ünïcode ✓");
    CHECK(cache_merge_headers(&c, m, 3) == 3);
    CHECK(c.n == 3 && c.msg[0].uid == 5 && c.msg[1].uid == 7 && c.msg[2].uid == 9);   // sorted
    CHECK(strcmp(c.msg[2].subject, "Tab here and line") == 0);
    CHECK(cache_top_uid(&c) == 9);
    CHECK(cache_save(path, &c) == 0);
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    CHECK(access(tmp, F_OK) != 0);   // renamed away
    CHECK(cache_load(path, &d) == 0);
    CHECK(d.uidvalidity == 77 && d.n == 3);
    CHECK(d.msg[0].uid == 5 && d.msg[0].flags == 1 && d.msg[0].date == 1700000005);
    CHECK(strcmp(d.msg[0].from, "Ann <ann@b.com>") == 0 && strcmp(d.msg[0].subject, "Hello") == 0);
    CHECK(strcmp(d.msg[1].from, "Çé ü") == 0 && strcmp(d.msg[1].subject, "Ünïcode ✓") == 0);
    CHECK(strcmp(d.msg[2].subject, "Tab here and line") == 0);
    cache_free(&d);
    cache_free(&c);
}

static void test_merge_flags_drop(void)
{
    cache_t c = { 0 };
    cache_reset(&c, 1);
    cache_msg_t m[4];
    put(&m[0], 3, 0, "a", "s3");
    put(&m[1], 4, 0, "b", "s4");
    CHECK(cache_merge_headers(&c, m, 2) == 2);
    put(&m[0], 4, 0, "other", "dup");      // cached already: ignored
    put(&m[1], 6, 0, "c", "s6");
    put(&m[2], 6, 0, "c2", "dup6");        // repeated in the same batch
    put(&m[3], 0, 0, "z", "uid 0");        // invalid
    CHECK(cache_merge_headers(&c, m, 4) == 1);
    CHECK(c.n == 3 && strcmp(c.msg[1].from, "b") == 0 && strcmp(c.msg[2].from, "c") == 0);
    CHECK(cache_set_flags(&c, 4, 0x05) == 0 && c.msg[1].flags == 5);
    CHECK(cache_set_flags(&c, 99, 1) == -1 && errno == ENOENT);
    uint32_t keep[] = { 6, 3, 100 };       // any order; 100 is not cached
    CHECK(cache_drop_missing(&c, keep, 3) == 1);
    CHECK(c.n == 2 && c.msg[0].uid == 3 && c.msg[1].uid == 6);
    CHECK(cache_remove(&c, 3) == 0 && c.n == 1 && c.msg[0].uid == 6);
    CHECK(cache_remove(&c, 3) == -1 && errno == ENOENT);
    CHECK(cache_drop_missing(&c, keep, 0) == 1 && c.n == 0);
    CHECK(cache_top_uid(&c) == 0);
    cache_free(&c);
}

static void test_cap(void)
{
    cache_t c = { 0 };
    cache_reset(&c, 1);
    cache_msg_t *m = calloc(CACHE_MAX_MSGS + 100, sizeof *m);
    for (int i = 0; i < CACHE_MAX_MSGS + 100; i++)
        put(&m[i], (uint32_t)(i + 1), 0, "f", "s");
    CHECK(cache_merge_headers(&c, m, CACHE_MAX_MSGS + 100) == CACHE_MAX_MSGS + 100);
    CHECK(c.n == CACHE_MAX_MSGS);
    CHECK(c.msg[0].uid == 101 && cache_top_uid(&c) == CACHE_MAX_MSGS + 100);
    put(&m[0], CACHE_MAX_MSGS + 101, 0, "f", "s");
    CHECK(cache_merge_headers(&c, m, 1) == 1 && c.n == CACHE_MAX_MSGS && c.msg[0].uid == 102);
    free(m);
    cache_free(&c);
}

static void test_reset_and_long_text(void)
{
    cache_t c = { 0 };
    cache_reset(&c, 5);
    cache_msg_t m;
    put(&m, 1, 0, "f", "s");
    memcpy(m.subject, "é", 2);   // a 2-byte char at the start; the field is full below
    memset(m.subject + 2, 'y', CACHE_SUBJECT_MAX - 3);
    m.subject[CACHE_SUBJECT_MAX - 1] = '\0';
    CHECK(cache_merge_headers(&c, &m, 1) == 1);
    cache_reset(&c, 6);
    CHECK(c.n == 0 && c.uidvalidity == 6);
    CHECK(cache_merge_headers(&c, &m, 1) == 1 && c.n == 1);
    cache_free(&c);
}

static void test_bad_files(void)
{
    char path[256];
    cache_t c;
    snprintf(path, sizeof path, "%s/none.idx", root);
    CHECK(cache_load(path, &c) == 0 && c.n == 0 && c.uidvalidity == 0);   // missing: empty, quiet
    cache_free(&c);

    const char *bad[] = {
        "",                                                   // empty file
        "garbage\n",                                          // no header
        "MAILIDX1\tabc\n",                                    // bad UIDVALIDITY
        "MAILIDX1\t5\n1\t0\t10\tf\n",                         // too few fields
        "MAILIDX1\t5\n2\t0\t10\tf\ts\n1\t0\t10\tf\ts\n",      // UIDs not ascending
        "MAILIDX1\t5\nx\t0\t10\tf\ts\n",                      // non-numeric uid
        "MAILIDX1\t5\n1\t0\t10\tf\ts",                        // cut short, no newline
        "MAILIDX1\t5\n0\t0\t10\tf\ts\n",                      // uid 0
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        snprintf(path, sizeof path, "%s/bad%zu.idx", root, i);
        write_file(path, bad[i]);
        CHECK(cache_load(path, &c) == 0 && c.n == 0 && c.uidvalidity == 0);
        cache_free(&c);
    }
    // a directory where the file should be: unreadable, also empty
    snprintf(path, sizeof path, "%s/rt", root);
    CHECK(cache_load(path, &c) == 0 && c.n == 0);
    cache_free(&c);
    // save into an impossible place fails with errno, leaving no temp file
    snprintf(path, sizeof path, "%s/bad0.idx/x/y.idx", root);
    cache_t e = { 0 };
    CHECK(cache_save(path, &e) == -1 && errno != 0);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/test_cache.%d", (int)getpid());
    mkdir(root, 0755);
    test_path();
    test_roundtrip();
    test_merge_flags_drop();
    test_cap();
    test_reset_and_long_text();
    test_bad_files();
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    if (system(cmd) != 0)
        printf("could not remove %s\n", root);
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
