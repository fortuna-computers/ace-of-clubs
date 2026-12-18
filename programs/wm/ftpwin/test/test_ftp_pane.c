// Host test for ftp_pane.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ftp_pane.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void parent_is(const char *in, const char *want)
{
    char b[64];
    fp_parent(in, b, sizeof b);
    if (strcmp(b, want) != 0) printf("  fp_parent(%s) = %s, want %s\n", in, b, want);
    CHECK(strcmp(b, want) == 0);
}

int main(void)
{
    ftp_entry e[] = {
        { "zeta.txt", FTP_FILE, 10, 0 }, { "Beta", FTP_DIR, 0, 0 }, { "alpha", FTP_DIR, -1, 0 },
        { "Apple.c", FTP_FILE, 5, 0 }, { "link", FTP_LINK, -1, 0 }, { "banana", FTP_FILE, 1, 0 },
    };
    fp_sort(e, 6);
    const char *want[] = { "alpha", "Beta", "Apple.c", "banana", "link", "zeta.txt" };
    for (int i = 0; i < 6; i++) CHECK(strcmp(e[i].name, want[i]) == 0);

    char row[128];
    fp_row_text(&e[2], row, sizeof row);
    CHECK(strcmp(row, "Apple.c\t5 B") == 0);
    fp_row_text(&e[0], row, sizeof row);        // a folder: no size
    CHECK(strcmp(row, "alpha\t") == 0);
    fp_row_text(&e[4], row, sizeof row);        // unknown size
    CHECK(strcmp(row, "link\t") == 0);
    ftp_entry d = { "f", FTP_FILE, 2048, 1797329040 };
    fp_row_text(&d, row, sizeof row);
    CHECK(strcmp(row, "f\t2.0 KB") == 0);   // the mtime is ignored

    CHECK(fp_is_folder(&e[0]) && fp_is_folder(&e[4]) && !fp_is_folder(&e[2]));

    parent_is("/a/b", "/a");
    parent_is("/a/b/", "/a");
    parent_is("/a", "/");
    parent_is("/", "/");
    parent_is("//", "/");
    parent_is("/a//b", "/a");
    CHECK(fp_has_up("/a") && !fp_has_up("/"));

    char j[16];
    CHECK(fp_join("/", "x", j, sizeof j) && strcmp(j, "/x") == 0);
    CHECK(fp_join("/a", "x", j, sizeof j) && strcmp(j, "/a/x") == 0);
    CHECK(!fp_join("/abcdefgh", "ijklmnop", j, sizeof j));

    char root[] = "/tmp/test_ftp_pane_XXXXXX";
    CHECK(mkdtemp(root) != NULL);
    char p[128];
    snprintf(p, sizeof p, "%s/sub", root);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/f.txt", root);
    FILE *f = fopen(p, "w");
    fputs("hello", f);
    fclose(f);
    ftp_entry *v;
    int n;
    CHECK(fp_read_local(root, &v, &n) == 0 && n == 2);
    fp_sort(v, n);
    CHECK(n == 2 && strcmp(v[0].name, "sub") == 0 && v[0].type == FTP_DIR);
    CHECK(n == 2 && strcmp(v[1].name, "f.txt") == 0 && v[1].type == FTP_FILE && v[1].size == 5 && v[1].mtime != 0);
    ftp_entries_free(v, n);
    CHECK(fp_read_local("/nonexistent-dir", &v, &n) == -1);
    snprintf(p, sizeof p, "rm -rf %s", root);
    if (system(p) != 0) puts("cleanup failed");

    CHECK(fp_open_check(FP_OPEN_ASK_BYTES, INT64_MAX) == FP_OPEN_GO);
    CHECK(fp_open_check(FP_OPEN_ASK_BYTES + 1, INT64_MAX) == FP_OPEN_ASK);
    CHECK(fp_open_check(FP_OPEN_ASK_BYTES + 1, 1000) == FP_OPEN_NO_ROOM);
    CHECK(fp_open_check(2000, 1000) == FP_OPEN_NO_ROOM);
    CHECK(fp_open_check(1000, 1000) == FP_OPEN_GO);
    CHECK(fp_open_check(-1, 0) == FP_OPEN_GO);
    CHECK(fp_open_check(0, 0) == FP_OPEN_GO);

    printf("test_ftp_pane: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
