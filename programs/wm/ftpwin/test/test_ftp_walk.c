// Host test for ftp_walk.c: a tree of three levels expands in depth-first order, links are skipped and
// counted, and a folder deeper than FW_MAX_DEPTH is refused.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ftp_walk.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char trace[2048];
static int folder_cb(void *ctx, const char *r, const char *l)
{
    (void)ctx;
    sprintf(trace + strlen(trace), "D%s=%s;", r, l);
    return 0;
}
static int file_cb(void *ctx, const char *r, const char *l, int64_t size)
{
    (void)ctx;
    sprintf(trace + strlen(trace), "F%s=%s:%lld;", r, l, (long long)size);
    return 0;
}
static int fail_cb(void *ctx, const char *r, const char *l, int64_t size)
{
    (void)ctx; (void)r; (void)l; (void)size;
    return -1;
}

int main(void)
{
    static const fw_ops ops = { folder_cb, file_cb };
    // /a: f1, sub (dir), ln (link); /a/sub: f2, deep (dir); /a/sub/deep: f3
    ftp_entry a[] = { { "f1", FTP_FILE, 10, 0 }, { "sub", FTP_DIR, -1, 0 }, { "ln", FTP_LINK, -1, 0 } };
    ftp_entry sub[] = { { "f2", FTP_FILE, 20, 0 }, { "deep", FTP_DIR, -1, 0 } };
    ftp_entry deep[] = { { "f3", FTP_FILE, -1, 0 }, { "dev", FTP_OTHER, -1, 0 } };

    fw *w = fw_new();
    CHECK(fw_push(w, "/a", "/l/a", 1) == 0);
    fw_dir d;
    CHECK(fw_pop(w, &d) == 1 && strcmp(d.remote, "/a") == 0);
    CHECK(fw_fold(w, &d, a, 3, &ops, NULL) == 0);
    fw_dir_free(&d);
    CHECK(fw_pending(w) == 1 && fw_skipped(w) == 1);
    CHECK(fw_pop(w, &d) == 1 && strcmp(d.remote, "/a/sub") == 0 && strcmp(d.local, "/l/a/sub") == 0 && d.depth == 2);
    CHECK(fw_fold(w, &d, sub, 2, &ops, NULL) == 0);
    fw_dir_free(&d);
    CHECK(fw_pop(w, &d) == 1 && d.depth == 3);
    CHECK(fw_fold(w, &d, deep, 2, &ops, NULL) == 0);
    fw_dir_free(&d);
    CHECK(fw_pop(w, &d) == 0 && fw_skipped(w) == 2);
    const char *want = "F/a/f1=/l/a/f1:10;D/a/sub=/l/a/sub;F/a/sub/f2=/l/a/sub/f2:20;D/a/sub/deep=/l/a/sub/deep;F/a/sub/deep/f3=/l/a/sub/deep/f3:-1;";
    if (strcmp(trace, want) != 0) printf("  trace: %s\n", trace);
    CHECK(strcmp(trace, want) == 0);

    // the second sub-folder of a folder is visited after the first one's whole subtree
    trace[0] = 0;
    ftp_entry two[] = { { "x", FTP_DIR, -1, 0 }, { "y", FTP_DIR, -1, 0 } };
    fw_push(w, "/t", "", 1);
    fw_pop(w, &d);
    CHECK(fw_fold(w, &d, two, 2, &ops, NULL) == 0);
    fw_dir_free(&d);
    CHECK(fw_pop(w, &d) == 1 && strcmp(d.remote, "/t/y") == 0 && strcmp(d.local, "") == 0);   // newest first
    fw_dir_free(&d);
    CHECK(fw_pop(w, &d) == 1 && strcmp(d.remote, "/t/x") == 0);
    fw_dir_free(&d);

    // depth: a folder at FW_MAX_DEPTH does not enter its sub-folders
    CHECK(fw_push(w, "/d", "", FW_MAX_DEPTH) == 0);
    CHECK(fw_push(w, "/d2", "", FW_MAX_DEPTH + 1) == -1);
    int before = fw_too_deep(w);
    fw_pop(w, &d);
    ftp_entry one[] = { { "s", FTP_DIR, -1, 0 }, { "g", FTP_FILE, 1, 0 } };
    CHECK(fw_fold(w, &d, one, 2, &ops, NULL) == 0);
    fw_dir_free(&d);
    CHECK(fw_too_deep(w) == before + 1 && fw_pending(w) == 0);

    // a callback that fails abandons the folder
    fw_dir f = { strdup("/f"), strdup(""), 1 };
    static const fw_ops bad = { folder_cb, fail_cb };
    CHECK(fw_fold(w, &f, one, 2, &bad, NULL) == -1);
    fw_dir_free(&f);
    fw_free(w);
    fw_free(NULL);
    printf("test_ftp_walk: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
