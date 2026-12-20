// Host test for rss_read.c (17.14c).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rss_read.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void basics(void)
{
    rss_read *r = rss_read_new();
    CHECK(r != NULL && !rss_read_dirty(r));
    CHECK(!rss_read_is(r, "http://a/", "k1"));
    CHECK(rss_read_set(r, "http://a/", "k1", true) == 0);
    CHECK(rss_read_is(r, "http://a/", "k1") && rss_read_dirty(r));
    CHECK(!rss_read_is(r, "http://b/", "k1"));   // same key, another feed
    CHECK(!rss_read_is(r, "http://a/", "k2"));
    CHECK(rss_read_set(r, "http://a/", "k1", false) == 0);
    CHECK(!rss_read_is(r, "http://a/", "k1"));
    CHECK(rss_read_set(r, "http://a/", "never", false) == 0);   // unset of what is not set
    rss_read_free(r);
}

static void empty_key(void)
{
    rss_read *r = rss_read_new();
    CHECK(rss_read_set(r, "http://a/", "", true) == 0);
    CHECK(!rss_read_is(r, "http://a/", "") && !rss_read_dirty(r));
    rss_read_free(r);
}

static void limit(void)
{
    rss_read *r = rss_read_new();
    char key[32];
    rss_read_set(r, "http://b/", "other", true);
    for (int i = 0; i < RSS_READ_PER_FEED + 1; i++) {
        snprintf(key, sizeof key, "k%d", i);
        CHECK(rss_read_set(r, "http://a/", key, true) == 0);
    }
    CHECK(!rss_read_is(r, "http://a/", "k0"));    // the oldest of that feed went
    CHECK(rss_read_is(r, "http://a/", "k1"));
    snprintf(key, sizeof key, "k%d", RSS_READ_PER_FEED);
    CHECK(rss_read_is(r, "http://a/", key));
    CHECK(rss_read_is(r, "http://b/", "other"));  // the other feed is untouched
    rss_read_free(r);
}

static void roundtrip(const char *dir)
{
    char path[512];
    snprintf(path, sizeof path, "%s/read", dir);
    rss_read *r = rss_read_new();
    CHECK(rss_read_load(r, path) == 0);           // missing file: empty
    rss_read_set(r, "http://a/", "k1", true);
    rss_read_set(r, "http://b/", "k1", true);
    CHECK(rss_read_save(r, path) == 0 && !rss_read_dirty(r));
    rss_read_free(r);

    r = rss_read_new();
    CHECK(rss_read_load(r, path) == 0);
    CHECK(rss_read_is(r, "http://a/", "k1") && rss_read_is(r, "http://b/", "k1"));
    CHECK(!rss_read_is(r, "http://a/", "k2") && !rss_read_dirty(r));
    rss_read_free(r);

    // Bad lines are dropped, the good ones kept.
    FILE *fp = fopen(path, "a");
    fputs("garbage\n0123 4567\nzzzzzzzzzzzzzzzz zzzzzzzzzzzzzzzz\n", fp);
    fclose(fp);
    r = rss_read_new();
    CHECK(rss_read_load(r, path) == 0);
    CHECK(rss_read_is(r, "http://a/", "k1") && rss_read_is(r, "http://b/", "k1"));
    CHECK(rss_read_save(r, path) == 0);
    rss_read_free(r);
    fp = fopen(path, "r");
    int lines = 0;
    char buf[80];
    while (fgets(buf, sizeof buf, fp) != NULL)
        lines++;
    fclose(fp);
    CHECK(lines == 2);
    unlink(path);
}

int main(int argc, char **argv)
{
    char dir[] = "/tmp/rss_read_XXXXXX";
    if (argc > 1)
        snprintf(dir, sizeof dir, "%s", argv[1]);
    else if (mkdtemp(dir) == NULL)
        return 1;
    basics();
    empty_key();
    limit();
    roundtrip(dir);
    if (argc <= 1)
        rmdir(dir);
    if (failures == 0)
        printf("test_rss_read: ok\n");
    return failures != 0;
}
