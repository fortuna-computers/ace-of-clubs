// Host test for bookmarks.c (17.2e1).
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bookmarks.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char root[128];

static char *P(const char *rel)
{
    static char buf[8][512];
    static int k;
    char *b = buf[k++ & 7];
    snprintf(b, 512, "%s/%s", root, rel);
    return b;
}

// The list's file text, for comparing; the caller frees.
static char *fmt(const bm_list *l)
{
    size_t n = 0;
    char *s = bm_format(l, &n);
    CHECK(s != NULL && strlen(s) == n);
    return s;
}

static bool format_is(const bm_list *l, const char *want)
{
    char *s = fmt(l);
    bool same = s != NULL && strcmp(s, want) == 0;
    if (!same)
        printf("  got [%s]\n", s != NULL ? s : "(null)");
    free(s);
    return same;
}

static bm_list *parsed(const char *text)
{
    bm_list *l = bm_new();
    CHECK(l != NULL && bm_parse(l, text, strlen(text)) == 0);
    return l;
}

static void test_parse(void)
{
    const char *in = "ftp://a/\tAlpha\n\nftp://b/\tBeta\nno tab here\nftp://c/\tGamma\n\t\n";
    bm_list *l = parsed(in);
    CHECK(bm_count(l) == 3);
    CHECK(strcmp(bm_url(l, 1), "ftp://b/") == 0 && strcmp(bm_title(l, 1), "Beta") == 0);
    CHECK(strcmp(bm_url(l, 2), "ftp://c/") == 0);
    CHECK(format_is(l, "ftp://a/\tAlpha\nftp://b/\tBeta\nno tab here\nftp://c/\tGamma\n\t\n"));
    CHECK(bm_url(l, 3) == NULL && errno == EINVAL);
    CHECK(bm_url(l, -1) == NULL && errno == EINVAL);
    bm_free(l);

    // Round trip, no final newline, CRLF.
    l = parsed("u1\tt1\r\nu2\t\nu3\tt3");
    CHECK(bm_count(l) == 3);
    CHECK(strcmp(bm_title(l, 0), "t1") == 0 && strcmp(bm_title(l, 1), "") == 0);
    char *a = fmt(l);
    bm_list *m = parsed(a);
    char *b = fmt(m);
    CHECK(strcmp(a, "u1\tt1\nu2\t\nu3\tt3\n") == 0 && strcmp(a, b) == 0);
    free(a), free(b);
    bm_free(l), bm_free(m);

    // parse replaces the contents
    l = parsed("a\tb\n");
    CHECK(bm_parse(l, "", 0) == 0 && bm_count(l) == 0 && format_is(l, ""));
    bm_free(l);
    bm_free(NULL);
}

static void test_add(void)
{
    bm_list *l = bm_new();
    CHECK(bm_add(l, "u", "a\tb\nc") == 0 && strcmp(bm_title(l, 0), "a b c") == 0);

    char long100[101];
    memset(long100, 'x', 100), long100[100] = '\0';
    CHECK(bm_add(l, "u2", long100) == 0 && strlen(bm_title(l, 1)) == BM_TITLE_MAX);

    // 79 ASCII bytes then a 3-byte character: the 80th byte is inside it, so it is cut before.
    char mb[100];
    memset(mb, 'y', 79);
    strcpy(mb + 79, "\xe2\x82\xac" "tail");
    CHECK(bm_add(l, "u3", mb) == 0 && strlen(bm_title(l, 2)) == 79);
    CHECK(bm_add(l, "u4", NULL) == 0 && strcmp(bm_title(l, 3), "") == 0);

    CHECK(bm_add(l, "", "t") == -1 && errno == EINVAL);
    CHECK(bm_add(l, NULL, "t") == -1 && errno == EINVAL);
    CHECK(bm_add(l, "a\tb", "t") == -1 && errno == EINVAL);
    CHECK(bm_add(l, "a\nb", "t") == -1 && errno == EINVAL);
    CHECK(bm_count(l) == 4);
    bm_free(l);

    l = bm_new();
    char url[32];
    for (int i = 0; i < BM_MAX; i++) {
        snprintf(url, sizeof url, "u%d", i);
        CHECK(bm_add(l, url, "t") == 0);
    }
    char *before = fmt(l);
    CHECK(bm_add(l, "extra", "t") == -1 && errno == ENOSPC);
    CHECK(bm_count(l) == BM_MAX && format_is(l, before));
    free(before);
    bm_free(l);
}

static void test_edit(void)
{
    bm_list *l = parsed("a\t1\nraw1\nb\t2\nraw2\nc\t3\nd\t4\n");
    CHECK(bm_move(l, 0, -1) == 0 && format_is(l, "a\t1\nraw1\nb\t2\nraw2\nc\t3\nd\t4\n"));
    CHECK(bm_move(l, 3, 1) == 0 && format_is(l, "a\t1\nraw1\nb\t2\nraw2\nc\t3\nd\t4\n"));
    // b moves up past raw1: the swap is between good entries; raw lines keep their places
    CHECK(bm_move(l, 1, -1) == 0 && format_is(l, "b\t2\nraw1\na\t1\nraw2\nc\t3\nd\t4\n"));
    CHECK(bm_move(l, 1, 1) == 0 && format_is(l, "b\t2\nraw1\nc\t3\nraw2\na\t1\nd\t4\n"));
    CHECK(bm_move(l, 1, 2) == -1 && errno == EINVAL);
    CHECK(bm_move(l, 9, 1) == -1 && errno == EINVAL);

    CHECK(bm_rename(l, 0, "new\ttitle") == 0 && strcmp(bm_title(l, 0), "new title") == 0);
    CHECK(bm_rename(l, 4, "x") == -1 && errno == EINVAL);

    CHECK(bm_delete(l, 1) == 0 && bm_count(l) == 3);
    CHECK(format_is(l, "b\tnew title\nraw1\nraw2\na\t1\nd\t4\n"));
    CHECK(bm_delete(l, 3) == -1 && errno == EINVAL);
    CHECK(bm_delete(l, -1) == -1 && errno == EINVAL);
    bm_free(l);
}

static void test_file(void)
{
    bm_list *l = bm_new();
    CHECK(bm_add(l, "x", "y") == 0);
    CHECK(bm_load(l, P("missing")) == 0 && bm_count(l) == 0);

    CHECK(bm_add(l, "ftp://h/", "Host") == 0 && bm_add(l, "ftp://i/", "") == 0);
    CHECK(bm_save(l, P("bm")) == 0);
    CHECK(access(P("bm.tmp"), F_OK) != 0);
    bm_list *m = bm_new();
    CHECK(bm_load(m, P("bm")) == 0 && bm_count(m) == 2);
    char *a = fmt(l), *b = fmt(m);
    CHECK(strcmp(a, b) == 0);
    free(a), free(b);

    // A failed save leaves the old file.
    CHECK(bm_save(l, P("nodir/bm")) == -1 && errno == ENOENT);
    CHECK(bm_save(l, P("bm")) == 0);
    bm_delete(l, 0);
    CHECK(bm_save(l, P("nodir/bm")) == -1);
    CHECK(bm_load(m, P("bm")) == 0 && bm_count(m) == 2);

    // 65 KB: too big, and the list is left empty.
    FILE *f = fopen(P("big"), "w");
    for (int i = 0; i < 65; i++) {
        char line[1024];
        memset(line, 'a', sizeof line);
        line[1022] = '\t', line[1023] = '\n';
        fwrite(line, 1, sizeof line, f);
    }
    fclose(f);
    CHECK(bm_load(m, P("big")) == -1 && errno == EFBIG && bm_count(m) == 0);
    bm_free(l), bm_free(m);
}

static void test_display(void)
{
    char o[64];
    CHECK(!strcmp(bm_url_display("ftp://bob:secret@h:2121/pub", o, sizeof o), "ftp://bob@h:2121/pub"));
    CHECK(!strcmp(bm_url_display("ftp://bob@h/pub", o, sizeof o), "ftp://bob@h/pub"));
    CHECK(!strcmp(bm_url_display("ftp://h/pub", o, sizeof o), "ftp://h/pub"));
    CHECK(!strcmp(bm_url_display("ftp://h/a:b@c", o, sizeof o), "ftp://h/a:b@c"));
    CHECK(!strcmp(bm_url_display("ftp://bob:p%40ss@h/", o, sizeof o), "ftp://bob@h/"));
    CHECK(!strcmp(bm_url_display("ftp://:pw@h/", o, sizeof o), "ftp://@h/"));
    CHECK(!strcmp(bm_url_display("gopher://h:70/1/x", o, sizeof o), "gopher://h:70/1/x"));
    CHECK(!strcmp(bm_url_display("junk", o, sizeof o), "junk"));
    char s8[8];
    CHECK(!strcmp(bm_url_display("ftp://bob:secret@h/pub", s8, sizeof s8), "ftp://b"));
    char u5[5];
    CHECK(!strcmp(bm_url_display("abc\xC3\xA9z", u5, sizeof u5), "abc"));
    char z[2] = { 'x', 'y' };
    bm_url_display("abc", z, 0);
    CHECK(z[0] == 'x' && z[1] == 'y');
}

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    fputs(text, f);
    fclose(f);
}

static void test_desc(void)
{
    // A third field is the description; a tab inside it becomes a space.
    bm_list *l = parsed("a://x\tAlpha\tFirst one\na://y\tBeta\na://z\tGamma\tp\tq\n");
    CHECK(bm_count(l) == 3);
    CHECK(strcmp(bm_title(l, 0), "Alpha") == 0 && strcmp(bm_desc(l, 0), "First one") == 0);
    CHECK(strcmp(bm_title(l, 1), "Beta") == 0 && strcmp(bm_desc(l, 1), "") == 0);
    CHECK(strcmp(bm_desc(l, 2), "p q") == 0);
    CHECK(bm_desc(l, 3) == NULL && errno == EINVAL);
    CHECK(bm_desc(l, -1) == NULL && errno == EINVAL);

    // Written back with \tdesc only when set; a list without any is byte for byte as before.
    CHECK(format_is(l, "a://x\tAlpha\tFirst one\na://y\tBeta\na://z\tGamma\tp q\n"));
    bm_list *m = parsed("a://x\tA\na://y\t\n");
    CHECK(format_is(m, "a://x\tA\na://y\t\n"));
    bm_add(m, "a://n", "New");
    CHECK(strcmp(bm_desc(m, 2), "") == 0);

    // bm_set_desc cleans, cuts on a UTF-8 boundary, clears, and checks the index.
    CHECK(bm_set_desc(m, 0, "a\tb\nc") == 0 && strcmp(bm_desc(m, 0), "a b c") == 0);
    char big[300];
    memset(big, 'x', sizeof big);
    big[sizeof big - 1] = '\0';
    CHECK(bm_set_desc(m, 1, big) == 0 && strlen(bm_desc(m, 1)) == BM_DESC_MAX);
    memset(big, 'x', sizeof big);
    big[BM_DESC_MAX - 1] = (char)0xC3, big[BM_DESC_MAX] = (char)0xA9, big[BM_DESC_MAX + 1] = '\0';
    CHECK(bm_set_desc(m, 1, big) == 0 && strlen(bm_desc(m, 1)) == BM_DESC_MAX - 1);
    CHECK(bm_set_desc(m, 0, "") == 0 && strcmp(bm_desc(m, 0), "") == 0);
    CHECK(bm_set_desc(m, 5, "x") == -1 && errno == EINVAL);

    // Move and delete carry the description with the row.
    bm_set_desc(m, 0, "zero");
    bm_set_desc(m, 1, "one");
    CHECK(bm_move(m, 0, 1) == 0);
    CHECK(strcmp(bm_desc(m, 0), "one") == 0 && strcmp(bm_desc(m, 1), "zero") == 0);
    CHECK(bm_delete(m, 0) == 0 && strcmp(bm_desc(m, 0), "zero") == 0);
    bm_free(l), bm_free(m);
}

static void test_load_or_default(void)
{
    write_file(P("rom"), "r://1\tRom One\tfrom rom\nr://2\tRom Two\n");
    write_file(P("home"), "h://1\tHome\n");
    write_file(P("homeempty"), "");
    bm_list *l = bm_new();
    bool rom = true;

    CHECK(bm_load_or_default(l, P("home"), P("rom"), &rom) == 0 && !rom);
    CHECK(bm_count(l) == 1 && strcmp(bm_url(l, 0), "h://1") == 0);
    CHECK(bm_load_or_default(l, P("homeempty"), P("rom"), &rom) == 0 && !rom && bm_count(l) == 0);

    CHECK(bm_load_or_default(l, P("nohome"), P("rom"), &rom) == 0 && rom);
    CHECK(bm_count(l) == 2 && strcmp(bm_desc(l, 0), "from rom") == 0);
    CHECK(access(P("nohome"), F_OK) != 0);   // loading writes nothing
    CHECK(bm_save(l, P("nohome")) == 0);
    bm_list *m = bm_new();
    CHECK(bm_load(m, P("nohome")) == 0 && bm_count(m) == 2 && strcmp(bm_desc(m, 0), "from rom") == 0);

    rom = true;
    CHECK(bm_load_or_default(l, P("nohome2"), P("norom"), &rom) == 0 && !rom && bm_count(l) == 0);
    CHECK(bm_load_or_default(l, P("nohome2"), P("rom"), NULL) == 0 && bm_count(l) == 2);

    // A home file that exists but cannot be read wins: no fallback (a directory fails to read).
    CHECK(mkdir(P("homedir"), 0700) == 0);
    CHECK(bm_load_or_default(l, P("homedir"), P("rom"), &rom) == -1 && !rom);
    bm_free(l), bm_free(m);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/test_bookmarks_XXXXXX");
    if (mkdtemp(root) == NULL) {
        perror("mkdtemp");
        return 1;
    }
    test_parse();
    test_add();
    test_edit();
    test_file();
    test_desc();
    test_load_or_default();
    test_display();
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    if (system(cmd) != 0)
        printf("could not remove %s\n", root);
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
