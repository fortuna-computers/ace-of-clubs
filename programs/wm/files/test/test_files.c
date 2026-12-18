// Host test for files_path.c, files_open.c and files_ops.c.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "files_clip.h"
#include "fmt_util.h"
#include "files_gui.h"
#include "files_open.h"
#include "files_ops.h"
#include "files_path.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char root[128];

static char *P(const char *rel)   // root + rel, in a rotating buffer
{
    static char buf[8][512];
    static int k;
    char *b = buf[k++ & 7];
    snprintf(b, 512, "%s/%s", root, rel);
    return b;
}

static void put(const char *rel, const char *text, size_t n)
{
    FILE *f = fopen(P(rel), "wb");
    if (!f) { printf("cannot create %s\n", P(rel)); exit(2); }
    fwrite(text, 1, n, f);
    fclose(f);
}

static void mk(const char *rel) { mkdir(P(rel), 0777); }

static void bigfile(const char *rel, size_t n)
{
    FILE *f = fopen(P(rel), "wb");
    for (size_t i = 0; i < n; i++)
        fputc((int)(i * 7 % 251), f);
    fclose(f);
}

static bool there(const char *rel) { struct stat st; return lstat(P(rel), &st) == 0; }

static bool same_file(const char *a, const char *b)
{
    FILE *fa = fopen(P(a), "rb"), *fb = fopen(P(b), "rb");
    bool ok = fa && fb;
    int ca, cb;
    while (ok) {
        ca = fgetc(fa);
        cb = fgetc(fb);
        if (ca != cb) ok = false;
        if (ca == EOF) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return ok;
}

static int nfds(void)
{
    int n = 0;
    DIR *d = opendir("/proc/self/fd");
    while (d && readdir(d)) n++;
    if (d) closedir(d);
    return n - 2;   // "." and ".."
}

static void fresh(void)
{
    char cmd[256];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'/*", root);
    if (system(cmd)) exit(2);
}

// Runs a job to the end (answering every question with ask_reply); returns the
// final state. steps counts the fj_step calls.
static fj_state run(fj_job *j, fj_reply ask_reply, int *steps, int *asks)
{
    int guard = 0;
    for (;;) {
        fj_state s = fj_step(j);
        if (steps) (*steps)++;
        if (s == FJ_ASK) {
            if (asks) (*asks)++;
            fj_answer(j, ask_reply);
            continue;
        }
        if (s != FJ_MORE) return s;
        if (++guard > 100000) return FJ_FAILED;
    }
}

static fj_state do_job(fj_kind k, const char *src_rel[], int n, const char *dest_rel, fj_reply r)
{
    char *srcs[8];
    for (int i = 0; i < n; i++) srcs[i] = strdup(P(src_rel[i]));
    fj_job *j = fj_new(k, (const char *const *)srcs, n, dest_rel ? P(dest_rel) : NULL);
    fj_state s = j ? run(j, r, NULL, NULL) : FJ_FAILED;
    if (j) fj_free(j);
    for (int i = 0; i < n; i++) free(srcs[i]);
    return s;
}

static void test_path(void)
{
    char b[64];
    CHECK(fp_volume("/", b, sizeof b) == 0 && b[0] == '\0');
    CHECK(fp_volume("/sd", b, sizeof b) == 0 && !strcmp(b, "sd"));
    CHECK(fp_volume("/sd/a/b", b, sizeof b) == 0 && !strcmp(b, "sd"));
    CHECK(fp_volume("/sd/a", b, 2) == -1 && errno == ENAMETOOLONG);
    CHECK(fp_same_volume("/sd/a", "/sd/b/c"));
    CHECK(!fp_same_volume("/sd/a", "/rom/a"));
    CHECK(fp_read_only("/") && fp_read_only("/sys") && fp_read_only("/sys/x"));
    CHECK(!fp_read_only("/sysx") && !fp_read_only("/sd"));
    CHECK(fp_inside("/sd/a", "/sd/a/b") && !fp_inside("/sd/a", "/sd/ab") && fp_inside("/sd/a", "/sd/a"));
    CHECK(fp_inside("/", "/sd") && !fp_inside("/sd/a/b", "/sd/a"));
    CHECK(fp_under_home("/sd/home", "/sd/home") && fp_under_home("/sd/home", "/sd/home/a/b"));
    CHECK(!fp_under_home("/sd/home", "/sd/homework") && !fp_under_home("/sd/home", "/sd"));
    CHECK(!fp_under_home(NULL, "/sd") && !fp_under_home("", "/sd") && !fp_under_home("/", "/sd"));
    CHECK(fp_under_home("/sd/home/", "/sd/home/a") && !strcmp(fp_home_rest("/sd/home/", "/sd/home/a"), "/a"));
    CHECK(!strcmp(fp_home_rest("/sd/home", "/sd/home"), "") && !strcmp(fp_home_rest("/sd/home", "/sd/home/a/b"), "/a/b"));
    char n255[256], n256[257];
    memset(n255, 'x', 255); n255[255] = 0;
    memset(n256, 'x', 256); n256[256] = 0;
    CHECK(fp_valid_name("a.txt") && fp_valid_name(n255) && !fp_valid_name(n256));
    CHECK(!fp_valid_name("") && !fp_valid_name(".") && !fp_valid_name("..") && !fp_valid_name("a/b"));
    CHECK(fp_join(b, sizeof b, "/sd", "a") == 0 && !strcmp(b, "/sd/a"));
    CHECK(fp_join(b, sizeof b, "/", "a") == 0 && !strcmp(b, "/a"));
    CHECK(fp_join(b, 4, "/sd", "abc") == -1 && errno == ENAMETOOLONG);
    CHECK(fp_parent(b, sizeof b, "/sd") == 0 && !strcmp(b, "/"));
    CHECK(fp_parent(b, sizeof b, "/") == 0 && !strcmp(b, "/"));
    CHECK(fp_parent(b, sizeof b, "/sd/a/b") == 0 && !strcmp(b, "/sd/a"));
}

static bool free_all(const char *p) { (void)p; return false; }
static bool first_taken(const char *p) { return strstr(p, "/Copy") == NULL; }
static bool two_taken(const char *p) { return strstr(p, "Copy (2)") == NULL; }
static bool all_taken(const char *p) { (void)p; return true; }

static void test_copy_name(void)
{
    char b[64];
    CHECK(fp_copy_name(b, sizeof b, "/d", "n", free_all) == 0 && !strcmp(b, "n"));
    CHECK(fp_copy_name(b, sizeof b, "/d", "n", first_taken) == 0 && !strcmp(b, "Copy of n"));
    CHECK(fp_copy_name(b, sizeof b, "/d", "n", two_taken) == 0 && !strcmp(b, "Copy (2) of n"));
    CHECK(fp_copy_name(b, sizeof b, "/d", "n", all_taken) == -1 && errno == EEXIST);
}

static void test_open(void)
{
    const unsigned char elf[] = { 0x7f, 'E', 'L', 'F', 1, 0 };
    const unsigned char bin[] = { 1, 2, 0, 3 };
    const unsigned char txt[] = "hello";
    CHECK(fo_open_with("a.txt", txt, 5, false, false) == FO_NOTEPAD);
    CHECK(fo_open_with("README.MD", txt, 5, false, false) == FO_MDVIEW && fo_open_with("a.md", bin, 4, false, false) == FO_MDVIEW);
    CHECK(!strcmp(fo_opener_path(FO_MDVIEW), "/sys/wm/mdview"));
    CHECK(fo_open_with("a.wav", bin, 4, false, false) == FO_PLAYER && fo_open_with("B.WAV", txt, 5, false, false) == FO_PLAYER);
    CHECK(fo_open_with("a.mp3", bin, 4, false, false) == FO_PLAYER && fo_open_with("B.MP3", txt, 5, false, false) == FO_PLAYER);
    CHECK(fo_open_with("song.mod", bin, 4, false, false) == FO_PLAYER && fo_open_with("S.MOD", txt, 5, false, false) == FO_PLAYER);
    CHECK(fo_open_with("song.xm", bin, 4, false, false) == FO_PLAYER && fo_open_with("S.XM", txt, 5, false, false) == FO_PLAYER);
    CHECK(!strcmp(fo_opener_path(FO_PLAYER), "/sys/wm/player"));
    CHECK(fo_open_with("x.lua", bin, 4, false, false) == FO_NOTEPAD);   // extension beats content
    CHECK(fo_open_with("main.c", txt, 5, false, false) == FO_NOTEPAD && fo_open_with("a.h", txt, 5, false, false) == FO_NOTEPAD);
    CHECK(fo_open_with("a.conf", txt, 5, false, false) == FO_NOTEPAD && fo_open_with("a.ini", txt, 5, false, false) == FO_NOTEPAD);
    CHECK(fo_open_with("a.menu", txt, 5, false, false) == FO_NOTEPAD && fo_open_with("a.sh", txt, 5, false, false) == FO_NOTEPAD);
    CHECK(fo_open_with(".shrc", txt, 5, false, false) == FO_NOTEPAD);
    CHECK(fo_open_with("prog", elf, 6, true, false) == FO_TERM);
    CHECK(fo_open_with("prog", elf, 6, true, true) == FO_SELF);   // a window program
    CHECK(fo_open_with("a.txt", txt, 5, false, true) == FO_NOTEPAD);   // gui only counts with the execute bit
    CHECK(fo_opener_path(FO_SELF) == NULL);   // the execute bit decides
    CHECK(fo_open_with("prog.txt", elf, 6, true, false) == FO_TERM);
    CHECK(fo_open_with("prog", elf, 6, false, false) == FO_HEXEDIT);   // an ELF without it is data
    CHECK(fo_open_with("x.lua", txt, 5, true, false) == FO_TERM);   // an executable "#!" script
    CHECK(fo_open_with("x.lua", txt, 5, false, false) == FO_NOTEPAD);
    CHECK(fo_open_with("data.bin", bin, 4, false, false) == FO_HEXEDIT);
    CHECK(fo_open_with("a.fvb", bin, 4, false, false) == FO_PIXED && fo_open_with("A.FVB", txt, 5, false, false) == FO_PIXED);
    CHECK(fo_open_with("cat.fvb.gz", bin, 4, false, false) == FO_PIXED && fo_open_with("x.gz", bin, 4, false, false) == FO_HEXEDIT);
    CHECK(strcmp(fo_opener_path(FO_PIXED), "/sys/wm/pixed") == 0);
    CHECK(fo_open_with("empty", NULL, 0, false, false) == FO_NOTEPAD);
    CHECK(fo_open_with("notes", txt, 5, false, false) == FO_NOTEPAD);
    CHECK(!strcmp(fo_opener_path(FO_NOTEPAD), "/sys/wm/notepad"));
    CHECK(!strcmp(fo_opener_path(FO_TERM), "/sys/wm/term"));
    CHECK(!strcmp(fo_opener_path(FO_HEXEDIT), "/sys/wm/hexedit"));
}

static void test_new_args(void)
{
    const char *s[] = { "/a" };
    CHECK(fj_new(FJ_COPY, s, 1, NULL) == NULL && errno == EINVAL);
    CHECK(fj_new(FJ_COPY, s, 0, "/d") == NULL && errno == EINVAL);
    CHECK(fj_new((fj_kind)9, s, 1, "/d") == NULL && errno == EINVAL);
    fj_job *j = fj_new(FJ_DELETE, s, 1, NULL);
    CHECK(j != NULL);
    fj_free(j);
}

static void test_copy(void)
{
    fresh();
    put("f", "hello world", 11);
    mk("dst");
    const char *a[] = { "f" };
    CHECK(do_job(FJ_COPY, a, 1, "dst", FJ_STOP) == FJ_DONE);
    CHECK(same_file("f", "dst/f"));

    // a tree three levels deep with an empty folder
    mk("t"); mk("t/a"); mk("t/a/b"); mk("t/empty"); put("t/a/b/x", "xx", 2); put("t/y", "y", 1);
    const char *t[] = { "t" };
    CHECK(do_job(FJ_COPY, t, 1, "dst", FJ_STOP) == FJ_DONE);
    CHECK(same_file("t/a/b/x", "dst/t/a/b/x") && same_file("t/y", "dst/t/y"));
    struct stat st;
    CHECK(stat(P("dst/t/empty"), &st) == 0 && S_ISDIR(st.st_mode));

    // into its own folder: "Copy of"
    char *root_dest = strdup(root);
    char *srcs[1] = { strdup(P("f")) };
    fj_job *j = fj_new(FJ_COPY, (const char *const *)srcs, 1, root_dest);
    int asks = 0;
    CHECK(run(j, FJ_STOP, NULL, &asks) == FJ_DONE && asks == 0);
    fj_free(j);
    CHECK(same_file("f", "Copy of f"));
    j = fj_new(FJ_COPY, (const char *const *)srcs, 1, root_dest);
    CHECK(run(j, FJ_STOP, NULL, &asks) == FJ_DONE && asks == 0);
    fj_free(j);
    CHECK(same_file("f", "Copy (2) of f"));
    free(srcs[0]); free(root_dest);

    // a 10 KB file: three work steps of FJ_MORE, then FJ_DONE; totals match
    fresh();
    bigfile("big", 10240); mk("d");
    srcs[0] = strdup(P("big"));
    j = fj_new(FJ_COPY, (const char *const *)srcs, 1, P("d"));
    long long done, total;
    const char *cur;
    fj_progress(j, &done, &total, &cur);
    CHECK(done == 0 && total == 0);
    fj_state s;
    int chunks = 0;
    long long last = 0;
    while ((s = fj_step(j)) == FJ_MORE) {
        fj_progress(j, &done, &total, &cur);
        if (done > last) chunks++;
        last = done;
    }
    CHECK(s == FJ_DONE);
    fj_progress(j, &done, &total, &cur);
    CHECK(done == 10240 && total == 10240);
    CHECK(chunks == 3);   // 4096 + 4096 + 2048, each a FJ_MORE before FJ_DONE
    CHECK(fj_step(j) == FJ_DONE);   // stays done
    fj_free(j);
    CHECK(same_file("big", "d/big"));
    free(srcs[0]);

    // empty file
    put("e", "", 0);
    const char *e[] = { "e" };
    CHECK(do_job(FJ_COPY, e, 1, "d", FJ_STOP) == FJ_DONE && there("d/e"));
}

static void test_clash(void)
{
    fresh();
    put("f", "new", 3); mk("d"); put("d/f", "old", 3);
    const char *a[] = { "f" };
    char *srcs[1] = { strdup(P("f")) };
    fj_job *j = fj_new(FJ_COPY, (const char *const *)srcs, 1, P("d"));
    fj_state s;
    while ((s = fj_step(j)) == FJ_MORE) ;
    CHECK(s == FJ_ASK);
    CHECK(!strcmp(fj_clash(j), P("d/f")));
    CHECK(fj_step(j) == FJ_ASK);   // repeats until answered
    fj_answer(j, FJ_SKIP);
    CHECK(run(j, FJ_STOP, NULL, NULL) == FJ_DONE);
    fj_free(j);
    CHECK(same_file("d/f", "d/f") && !same_file("f", "d/f"));

    CHECK(do_job(FJ_COPY, a, 1, "d", FJ_REPLACE) == FJ_DONE && same_file("f", "d/f"));

    put("d/f", "old", 3);
    CHECK(do_job(FJ_COPY, a, 1, "d", FJ_STOP) == FJ_CANCELLED && !same_file("f", "d/f"));

    // folder merge: asks per clashing file, not for the folder's nested folders
    fresh();
    mk("s"); mk("s/sub"); put("s/a", "A", 1); put("s/sub/b", "B", 1); put("s/c", "C", 1);
    mk("d"); mk("d/s"); mk("d/s/sub"); put("d/s/a", "old", 3); put("d/s/sub/b", "old", 3);
    const char *sv[] = { "s" };
    srcs[0] = strdup(P("s"));
    j = fj_new(FJ_COPY, (const char *const *)srcs, 1, P("d"));
    int asks = 0;
    CHECK(run(j, FJ_REPLACE, NULL, &asks) == FJ_DONE);
    fj_free(j);
    CHECK(asks == 3);   // the folder, d/s/a, d/s/sub/b
    CHECK(same_file("s/a", "d/s/a") && same_file("s/sub/b", "d/s/sub/b") && same_file("s/c", "d/s/c"));
    (void)sv;
    free(srcs[0]);
}

static void test_move(void)
{
    fresh();
    put("f", "data", 4); mk("d"); mk("t"); mk("t/in"); put("t/in/x", "x", 1);
    const char *f[] = { "f" }, *t[] = { "t" };
    CHECK(do_job(FJ_MOVE_RENAME, f, 1, "d", FJ_STOP) == FJ_DONE);
    CHECK(!there("f") && there("d/f"));
    CHECK(do_job(FJ_MOVE_RENAME, t, 1, "d", FJ_STOP) == FJ_DONE);
    CHECK(!there("t") && there("d/t/in/x"));

    // clash is asked before the rename replaces anything
    put("f", "new", 3);
    CHECK(do_job(FJ_MOVE_RENAME, f, 1, "d", FJ_SKIP) == FJ_DONE);
    CHECK(there("f") && !same_file("f", "d/f"));
    CHECK(do_job(FJ_MOVE_RENAME, f, 1, "d", FJ_STOP) == FJ_CANCELLED && there("f"));
    CHECK(do_job(FJ_MOVE_RENAME, f, 1, "d", FJ_REPLACE) == FJ_DONE && !there("f"));

    // folder merge falls back to copy and delete
    mk("m"); mk("m/q"); put("m/q/1", "1", 1); put("m/2", "2", 1);
    mk("d/m"); mk("d/m/q"); put("d/m/keep", "k", 1);
    const char *m[] = { "m" };
    CHECK(do_job(FJ_MOVE_RENAME, m, 1, "d", FJ_REPLACE) == FJ_DONE);
    CHECK(!there("m") && there("d/m/q/1") && there("d/m/2") && there("d/m/keep"));

    // move by copy
    fresh();
    mk("s"); mk("s/sub"); put("s/sub/x", "xx", 2); put("s/y", "y", 1); mk("d");
    const char *s[] = { "s" };
    CHECK(do_job(FJ_MOVE_COPY, s, 1, "d", FJ_STOP) == FJ_DONE);
    CHECK(!there("s") && there("d/s/sub/x") && there("d/s/y"));

    // skipped files stay in the source folder
    mk("s"); put("s/a", "new", 3); put("s/b", "b", 1);
    put("d/s/a", "old", 3);
    CHECK(do_job(FJ_MOVE_COPY, s, 1, "d", FJ_SKIP) == FJ_DONE);   // skips the folder itself
    CHECK(there("s/a") && there("s/b"));
}

static void test_move_failure(void)
{
    fresh();
    mk("s"); put("s/a", "a", 1); put("s/b", "b", 1); mk("d");
    mk("d/s"); put("d/s/b", "old", 3);
    chmod(P("d/s/b"), 0444);
    chmod(P("d/s"), 0555);
    const char *s[] = { "s" };
    fj_state st = do_job(FJ_MOVE_COPY, s, 1, "d", FJ_REPLACE);
    if (geteuid() == 0) {   // root ignores modes
        CHECK(st == FJ_DONE);
    } else {
        CHECK(st == FJ_FAILED);
        CHECK(there("s/a") && there("s/b"));
    }
    chmod(P("d/s"), 0755);
}

static void test_delete(void)
{
    fresh();
    put("f", "x", 1); mk("e"); mk("t"); mk("t/a"); mk("t/a/b"); put("t/a/b/c", "c", 1); put("t/z", "z", 1);
    const char *f[] = { "f", "e" }, *t[] = { "t" };
    CHECK(do_job(FJ_DELETE, f, 2, NULL, FJ_STOP) == FJ_DONE && !there("f") && !there("e"));
    char *srcs[1] = { strdup(P("t")) };
    fj_job *j = fj_new(FJ_DELETE, (const char *const *)srcs, 1, NULL);
    CHECK(run(j, FJ_STOP, NULL, NULL) == FJ_DONE);
    long long done, total;
    fj_progress(j, &done, &total, NULL);
    CHECK(total == 5 && done == 5);   // t, a, b, c, z
    fj_free(j);
    free(srcs[0]);
    CHECK(!there("t"));
    (void)t;
}

static void test_errors(void)
{
    fresh();
    mk("s"); mk("s/sub"); put("s/sub/x", "x", 1);
    const char *s[] = { "s" };
    // a folder into itself and into its subfolder
    char *srcs[1] = { strdup(P("s")) };
    fj_job *j = fj_new(FJ_COPY, (const char *const *)srcs, 1, P("s/sub"));
    fj_state st;
    while ((st = fj_step(j)) == FJ_MORE) ;
    const char *path;
    CHECK(st == FJ_FAILED && fj_error(j, &path) == EINVAL && !strcmp(path, P("s")));
    fj_free(j);
    j = fj_new(FJ_MOVE_RENAME, (const char *const *)srcs, 1, P("s"));
    while ((st = fj_step(j)) == FJ_MORE) ;
    CHECK(st == FJ_FAILED && fj_error(j, NULL) == EINVAL);
    fj_free(j);
    CHECK(!there("s/s") && !there("s/sub/s") && there("s/sub/x"));
    free(srcs[0]);

    // a missing source
    mk("d");
    const char *miss[] = { "nothere" };
    srcs[0] = strdup(P("nothere"));
    j = fj_new(FJ_COPY, (const char *const *)srcs, 1, P("d"));
    while ((st = fj_step(j)) == FJ_MORE) ;
    CHECK(st == FJ_FAILED && fj_error(j, &path) == ENOENT && !strcmp(path, P("nothere")));
    fj_free(j);
    free(srcs[0]);
    (void)s; (void)miss;
}

static void test_cancel(void)
{
    fresh();
    bigfile("big", 50000); mk("d");
    char *srcs[1] = { strdup(P("big")) };
    fj_job *j = fj_new(FJ_COPY, (const char *const *)srcs, 1, P("d"));
    long long done = 0, total = 0;
    while (done < 8192 || total == 0) {
        CHECK(fj_step(j) == FJ_MORE);
        fj_progress(j, &done, &total, NULL);
    }
    CHECK(there("d/big"));   // partial exists
    fj_cancel(j);
    CHECK(fj_step(j) == FJ_CANCELLED);
    CHECK(!there("d/big"));
    CHECK(fj_step(j) == FJ_CANCELLED);
    fj_free(j);
    free(srcs[0]);
}

static void test_fds(void)
{
    fresh();
    char rel[400] = "deep";
    mk(rel);
    for (int i = 0; i < 20; i++) {
        strcat(rel, "/l");
        mk(rel);
        char file[420];
        snprintf(file, sizeof file, "%s/f", rel);
        put(file, "data data", 9);
    }
    mk("d");
    char *srcs[1] = { strdup(P("deep")) };
    int base = nfds();
    int peak = 0;
    for (int pass = 0; pass < 2; pass++) {
        fj_job *j = fj_new(pass ? FJ_DELETE : FJ_COPY, (const char *const *)srcs, 1, pass ? NULL : P("d"));
        fj_state st;
        while ((st = fj_step(j)) == FJ_MORE) {
            int n = nfds();
            if (n > peak) peak = n;
        }
        CHECK(st == FJ_DONE);
        fj_free(j);
        if (!pass) CHECK(there("d/deep/l/l/l/l/l/l/l/l/l/l/l/l/l/l/l/l/l/l/l/l/f"));
        if (pass) CHECK(!there("deep"));
    }
    CHECK(peak <= base + 2);
    CHECK(nfds() == base);
    free(srcs[0]);
}

static void test_clip(void)
{
    fclip c = { 0 };
    const char *a[] = { "/sd/a", "/sd/b" }, *b[] = { "/sd/c" };
    CHECK(fclip_empty(&c));
    CHECK(fclip_set(&c, NULL, 0, false) == -1 && errno == EINVAL);
    CHECK(fclip_set(&c, a, 2, true) == 0 && c.n == 2 && c.cut && !strcmp(c.paths[1], "/sd/b"));
    CHECK(c.paths[0] != a[0]);   // a copy
    const char *bad[] = { "/sd/x", NULL };
    CHECK(fclip_set(&c, bad, 2, false) == -1 && errno == EINVAL);
    CHECK(c.n == 2 && c.cut);    // kept on failure
    CHECK(fclip_set(&c, b, 1, false) == 0 && c.n == 1 && !c.cut && !strcmp(c.paths[0], "/sd/c"));
    fclip_clear(&c);
    CHECK(fclip_empty(&c) && c.paths == NULL && !c.cut);
}

static void test_fmt(void)
{
    char b[32];
    fmt_size(0, b, sizeof b);
    CHECK(strcmp(b, "0 B") == 0);
    fmt_size(1023, b, sizeof b);
    CHECK(strcmp(b, "1023 B") == 0);
    fmt_size(1024, b, sizeof b);
    CHECK(strcmp(b, "1.0 KB") == 0);
    fmt_size(1536, b, sizeof b);
    CHECK(strcmp(b, "1.5 KB") == 0);
    fmt_size(1048575, b, sizeof b);
    CHECK(strcmp(b, "1024.0 KB") == 0);   // what the rule gives; accepted
    fmt_size(1048576, b, sizeof b);
    CHECK(strcmp(b, "1.0 MB") == 0);
    fmt_size((off_t)5 << 30, b, sizeof b);
    CHECK(strcmp(b, "5120.0 MB") == 0);
    setenv("TZ", "UTC", 1);
    tzset();
    fmt_date(1797329040, b, sizeof b);     // 2026-12-15 10:04:00 UTC
    CHECK(strcmp(b, "2026-12-15 10:04") == 0);
    fmt_date(0, b, sizeof b);
    CHECK(b[0] == '\0');
}

// ---- fg_is_gui -----------------------------------------------------------------------------------

static void put16(unsigned char *p, unsigned v) { p[0] = v & 255; p[1] = v >> 8; }
static void put32(unsigned char *p, unsigned v) { put16(p, v & 0xffff); put16(p + 2, v >> 16); }

// Write a little ELF32 file at root/name: a header, a .shstrtab and a section named `sec` (NULL: none).
// bad: 0 good, 1 truncated before the section headers, 2 shstrndx out of range, 3 name offset past the
// string table, 4 64-bit class.
static void make_elf(const char *name, const char *sec, int bad)
{
    unsigned char f[256] = { 0 };
    char tab[64];
    size_t t = 0;
    tab[t++] = 0;
    int off_shstr = (int)t; strcpy(tab + t, ".shstrtab"); t += 10;
    int off_sec = (int)t;
    if (sec) { strcpy(tab + t, sec); t += strlen(sec) + 1; }
    memcpy(f, "\x7f" "ELF", 4);
    f[4] = bad == 4 ? 2 : 1;
    f[5] = 1;
    unsigned tab_off = 64, sh_off = 128, nsec = 3;
    memcpy(f + tab_off, tab, t);
    put32(f + 32, sh_off);
    put16(f + 46, 40);
    put16(f + 48, nsec);
    put16(f + 50, bad == 2 ? 9 : 1);
    unsigned char *s1 = f + sh_off + 40, *s2 = f + sh_off + 80;
    put32(s1, off_shstr); put32(s1 + 16, tab_off); put32(s1 + 20, (unsigned)t);
    put32(s2, bad == 3 ? 500 : (unsigned)off_sec); put32(s2 + 16, tab_off); put32(s2 + 20, 1);
    size_t len = bad == 1 ? 100 : sh_off + 3 * 40;
    FILE *fp = fopen(P(name), "wb");
    fwrite(f, 1, len, fp);
    fclose(fp);
}

static void write_text(const char *name, const char *text)
{
    FILE *fp = fopen(P(name), "wb");
    fputs(text, fp);
    fclose(fp);
}

static bool gui_file(const char *name)
{
    unsigned char head[512];
    FILE *fp = fopen(P(name), "rb");
    size_t n = fp ? fread(head, 1, sizeof head, fp) : 0;
    if (fp)
        fclose(fp);
    return fg_is_gui(P(name), head, n);
}

static bool gui_text(const char *text, size_t n)   // a script whose first n bytes are `text`
{
    return fg_is_gui("/nonexistent", (const unsigned char *)text, n);
}

static void test_gui(void)
{
    make_elf("g.elf", ".ace.gui", 0);
    make_elf("plain.elf", ".other", 0);
    make_elf("none.elf", NULL, 0);
    make_elf("short.elf", ".ace.gu", 0);
    make_elf("long.elf", ".ace.guix", 0);
    make_elf("trunc.elf", ".ace.gui", 1);
    make_elf("idx.elf", ".ace.gui", 2);
    make_elf("name.elf", ".ace.gui", 3);
    make_elf("big.elf", ".ace.gui", 4);
    CHECK(gui_file("g.elf"));
    CHECK(!gui_file("plain.elf") && !gui_file("none.elf"));
    CHECK(!gui_file("short.elf") && !gui_file("long.elf"));
    CHECK(!gui_file("trunc.elf") && !gui_file("idx.elf") && !gui_file("name.elf") && !gui_file("big.elf"));
    write_text("data.bin", "\x01\x02\x03\x04 binary \x05 data");
    CHECK(!gui_file("data.bin"));

    char line[300];
    snprintf(line, sizeof line, "#!%s\n", P("g.elf"));
    write_text("s1", line);
    CHECK(gui_file("s1"));
    snprintf(line, sizeof line, "#!%s -x\n", P("plain.elf"));
    write_text("s2", line);
    CHECK(!gui_file("s2"));
    write_text("s3", "#!/no/such/interp\n");
    CHECK(!gui_file("s3"));
    snprintf(line, sizeof line, "#!%s\n", P("s4m"));   // an interpreter that is a script with the marker
    write_text("s4m", "# ace: gui\n");
    write_text("s4", line);
    CHECK(!gui_file("s4"));

    const char lua[] = "#!/sys/sh/lua\n\n-- ace: gui\nprint(1)\n";
    CHECK(gui_text(lua, sizeof lua - 1));
    const char sp[] = "#!/sys/sh/lua\n  -- ace: gui  \n";
    CHECK(gui_text(sp, sizeof sp - 1));
    const char more[] = "#!/sys/sh/lua\n-- ace: gui, please\n";
    CHECK(!gui_text(more, sizeof more - 1));
    const char sh[] = "#!/bin/sh\n# ace: gui\n";
    CHECK(gui_text(sh, sizeof sh - 1));
    const char crlf[] = "#!/sys/sh/lua\r\n-- ace: gui\r\nx\r\n";
    CHECK(gui_text(crlf, sizeof crlf - 1));
    char late[600];
    memset(late, '\n', sizeof late);
    memcpy(late + 512, "-- ace: gui\n", 12);
    CHECK(!gui_text(late, 512));
    CHECK(!gui_text("", 0));
    CHECK(!gui_text("#!", 2));
}

static void test_roots_diff(void)
{
    const char *old[] = { "sd", "sys" }, *cur[] = { "sd", "sys", "tmp" }, *cur2[] = { "sys" };
    bool drop[3], add[3];
    fp_roots_diff(old, 2, cur, 3, drop, add);
    CHECK(!drop[0] && !drop[1] && !add[0] && !add[1] && add[2]);
    fp_roots_diff(cur, 3, cur2, 1, drop, add);
    CHECK(drop[0] && !drop[1] && drop[2] && !add[0]);
    fp_roots_diff(old, 2, old, 2, drop, add);
    CHECK(!drop[0] && !drop[1] && !add[0] && !add[1]);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/test_files_XXXXXX");
    if (!mkdtemp(root)) { perror("mkdtemp"); return 2; }
    test_fmt();
    test_clip();
    test_path();
    test_roots_diff();
    test_copy_name();
    test_open();
    test_gui();
    test_new_args();
    test_copy();
    test_clash();
    test_move();
    test_move_failure();
    test_delete();
    test_errors();
    test_cancel();
    test_fds();
    fresh();
    rmdir(root);
    printf("test_files: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
