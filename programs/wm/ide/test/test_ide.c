// Host tests of the IDE core: recent list, file kinds, error scanner, run queue.
#include "../ide_conf.h"
#include "../ide_errscan.h"
#include "../ide_kind.h"
#include "../ide_recent.h"
#include "../ide_seq.h"
#include "../ide_defs.h"
#include "../ide_defscan.h"
#include "../ide_util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) CHECK(!strcmp((a), (b)))

struct cfg { char key[16][16], val[16][IDE_PATH_MAX]; int n; };
static int cfg_get(const char *k, char *buf, size_t n, void *u)
{
    struct cfg *c = u;
    for (int i = 0; i < c->n; i++)
        if (!strcmp(c->key[i], k) && c->val[i][0]) { snprintf(buf, n, "%s", c->val[i]); return 0; }
    return -1;
}
static int cfg_set(const char *k, const char *v, void *u)
{
    struct cfg *c = u;
    int i;
    for (i = 0; i < c->n; i++) if (!strcmp(c->key[i], k)) break;
    if (i == c->n) { strcpy(c->key[c->n++], k); }
    snprintf(c->val[i], IDE_PATH_MAX, "%s", v ? v : "");
    return 0;
}

static void test_recent(void)
{
    ide_recent r = {0};
    ide_recent_push(&r, "/a"); ide_recent_push(&r, "/b"); ide_recent_push(&r, "/c");
    CHECK(r.n == 3); STREQ(r.path[0], "/c"); STREQ(r.path[2], "/a");
    ide_recent_push(&r, "/a");
    CHECK(r.n == 3); STREQ(r.path[0], "/a"); STREQ(r.path[1], "/c"); STREQ(r.path[2], "/b");
    char p[8];
    for (int i = 0; i < 10; i++) { snprintf(p, sizeof p, "/p%d", i); ide_recent_push(&r, p); }
    CHECK(r.n == 8); STREQ(r.path[0], "/p9"); STREQ(r.path[7], "/p2");
    ide_recent_remove(&r, "/p5");
    CHECK(r.n == 7); STREQ(r.path[4], "/p4"); STREQ(r.path[5], "/p3");
    ide_recent_remove(&r, "/nope");
    CHECK(r.n == 7);

    struct cfg c = {0};
    cfg_set("recent1", "/x", &c); cfg_set("recent3", "/z", &c); cfg_set("recent4", "/x", &c);
    ide_recent_ops ops = { cfg_get, cfg_set, &c };
    CHECK(ide_recent_load(&r, &ops) == 0);
    CHECK(r.n == 2); STREQ(r.path[0], "/x"); STREQ(r.path[1], "/z");
    CHECK(ide_recent_save(&r, &ops) == 0);
    char v[IDE_PATH_MAX];
    CHECK(cfg_get("recent1", v, sizeof v, &c) == 0 && !strcmp(v, "/x"));
    CHECK(cfg_get("recent2", v, sizeof v, &c) == 0 && !strcmp(v, "/z"));
    CHECK(cfg_get("recent3", v, sizeof v, &c) == -1);
    CHECK(cfg_get("recent4", v, sizeof v, &c) == -1);
}

struct cfg2 { char key[64][24]; char val[64][IDE_PATH_MAX]; int n; };
static int c2_get(const char *k, char *buf, size_t n, void *u)
{
    struct cfg2 *c = u;
    for (int i = 0; i < c->n; i++)
        if (!strcmp(c->key[i], k) && c->val[i][0]) { snprintf(buf, n, "%s", c->val[i]); return 0; }
    return -1;
}
static int c2_set(const char *k, const char *v, void *u)
{
    struct cfg2 *c = u;
    int i;
    for (i = 0; i < c->n; i++) if (!strcmp(c->key[i], k)) break;
    if (i == c->n) strcpy(c->key[c->n++], k);
    snprintf(c->val[i], IDE_PATH_MAX, "%s", v ? v : "");
    return 0;
}
static int c2_fail(const char *k, const char *v, void *u)
{
    (void)v; (void)u;
    return strcmp(k, "vi") == 0 ? -1 : 0;
}

static void test_conf(void)
{
    ide_conf d, c;
    ide_conf_defaults(&d);
    CHECK(strcmp(d.font, "0") == 0 && d.tab_width == 4 && d.tab_spaces && !d.vi && d.auto_indent);
    CHECK(d.line_numbers && d.brackets && d.folding && !d.tree_right && d.toolbar && d.statusbar);
    CHECK(d.output_height == 120 && d.save_before_run && d.clear_output && !d.reopen);
    CHECK(d.md_open == IDE_MD_ASK && d.color[1] == -1);
    STREQ(d.lua, "/sys/sh/lua");

    struct cfg2 f = {0};
    ide_recent_ops ops = { c2_get, c2_set, &f };
    ide_conf_load(&c, &ops);                       // nothing set: the defaults
    CHECK(c.tab_width == 4 && c.md_open == IDE_MD_ASK);

    c2_set("tab_width", "8", &f); c2_set("vi", "yes", &f); c2_set("reopen", "1", &f);
    c2_set("color_keyword", "12", &f); c2_set("tree_side", "right", &f);
    c2_set("md_open", "viewer", &f); c2_set("lua", "/sd/lua", &f); c2_set("folding", "off", &f);
    ide_conf_load(&c, &ops);
    CHECK(c.tab_width == 8 && c.vi && c.reopen && c.color[1] == 12 && c.tree_right);
    CHECK(c.md_open == IDE_MD_VIEWER && !c.folding); STREQ(c.lua, "/sd/lua");

    // bad values: the default stays (stderr names the key)
    struct cfg2 g = {0};
    ide_recent_ops gops = { c2_get, c2_set, &g };
    c2_set("tab_width", "99", &g); c2_set("font", "x", &g); c2_set("vi", "maybe", &g);
    c2_set("color_string", "16", &g); c2_set("tree_side", "up", &g); c2_set("md_open", "no", &g);
    c2_set("output_height", "5", &g); c2_set("tab_spaces", "no", &g);
    ide_conf_load(&c, &gops);
    CHECK(c.tab_width == 4 && strcmp(c.font, "0") == 0 && !c.vi && c.color[3] == -1 && !c.tree_right);
    CHECK(c.md_open == IDE_MD_ASK && c.output_height == 120 && !c.tab_spaces);

    // save: only what changed; a color back to the default is unset
    struct cfg2 s = {0};
    ide_recent_ops sops = { c2_get, c2_set, &s };
    ide_conf n = d;
    CHECK(ide_conf_save(&n, &d, &sops, NULL) == 0 && s.n == 0);
    n.tab_width = 2; n.color[5] = 4; n.tree_right = true; n.md_open = IDE_MD_EDITOR; n.vi = true;
    CHECK(ide_conf_save(&n, &d, &sops, NULL) == 0 && s.n == 5);
    char v[IDE_PATH_MAX];
    CHECK(c2_get("tab_width", v, sizeof v, &s) == 0 && !strcmp(v, "2"));
    CHECK(c2_get("color_comment", v, sizeof v, &s) == 0 && !strcmp(v, "4"));
    CHECK(c2_get("tree_side", v, sizeof v, &s) == 0 && !strcmp(v, "right"));
    CHECK(c2_get("md_open", v, sizeof v, &s) == 0 && !strcmp(v, "editor"));
    CHECK(c2_get("vi", v, sizeof v, &s) == 0 && !strcmp(v, "yes"));
    ide_conf m = n;
    m.color[5] = -1;
    CHECK(ide_conf_save(&m, &n, &sops, NULL) == 0);
    CHECK(c2_get("color_comment", v, sizeof v, &s) == -1);
    ide_conf_load(&c, &sops);                      // what was saved loads back
    CHECK(c.tab_width == 2 && c.color[5] == -1 && c.tree_right && c.vi && c.md_open == IDE_MD_EDITOR);

    // a failing write names its key
    ide_recent_ops fops = { c2_get, c2_fail, &s };
    const char *failed = NULL;
    ide_conf z = d;
    z.vi = true; strcpy(z.font, "2");
    CHECK(ide_conf_save(&z, &d, &fops, &failed) == -1 && failed != NULL && !strcmp(failed, "vi"));
    CHECK(ide_conf_default_color(1) == 3 && ide_conf_default_color(99) == 0);
}

static void test_kind(void)
{
    CHECK(ide_file_kind("a.lua", "x", 1) == IDE_KIND_LUA);
    CHECK(ide_file_kind("dir.d/A.LUA", "x", 1) == IDE_KIND_LUA);
    CHECK(ide_file_kind("a.tl", "x", 1) == IDE_KIND_TEAL);
    CHECK(ide_file_kind("dir.d/A.TL", "x", 1) == IDE_KIND_TEAL);
    CHECK(ide_file_kind("lualib/ace.d.tl", "x", 1) == IDE_KIND_TEAL);
    CHECK(ide_file_kind("a.c", "x", 1) == IDE_KIND_C);
    CHECK(ide_file_kind("a.H", "x", 1) == IDE_KIND_C);
    CHECK(ide_file_kind("a.md", "x", 1) == IDE_KIND_MARKDOWN);
    CHECK(ide_file_kind("a.markdown", "x", 1) == IDE_KIND_MARKDOWN);
    CHECK(ide_file_kind("README", "hi\n", 3) == IDE_KIND_TEXT);
    CHECK(ide_file_kind("dir.d/README", "hi\n", 3) == IDE_KIND_TEXT);
    CHECK(ide_file_kind("a.txt", "h\xc3\xa9", 3) == IDE_KIND_TEXT);
    CHECK(ide_file_kind("prog", "\x7f" "ELF\0\1", 6) == IDE_KIND_BINARY);
    CHECK(ide_file_kind("a.md", "ab\0cd", 5) == IDE_KIND_BINARY);
    CHECK(ide_file_kind("a.lua", "\xff\xfe", 2) == IDE_KIND_BINARY);
    CHECK(ide_file_kind("a.txt", "\xc3(", 2) == IDE_KIND_BINARY);
    CHECK(ide_file_kind("a.txt", "\xed\xa0\x80", 3) == IDE_KIND_BINARY);     // surrogate
    CHECK(ide_file_kind("a.txt", "\xc0\x80", 2) == IDE_KIND_BINARY);         // overlong
    CHECK(ide_file_kind("a.txt", "", 0) == IDE_KIND_TEXT);
    CHECK(ide_file_kind("a.c", "", 0) == IDE_KIND_C);

    static char buf[IDE_KIND_HEAD + 100];
    memset(buf, 'a', sizeof buf);
    memcpy(buf + IDE_KIND_HEAD - 1, "\xe2\x82\xac", 3);      // a euro sign cut after its first byte
    CHECK(ide_file_kind("a.txt", buf, IDE_KIND_HEAD) == IDE_KIND_TEXT);
    CHECK(ide_file_kind("a.txt", buf, sizeof buf) == IDE_KIND_TEXT);
    buf[IDE_KIND_HEAD + 10] = 0;                                // beyond the head: not looked at
    CHECK(ide_file_kind("a.txt", buf, sizeof buf) == IDE_KIND_TEXT);
    buf[IDE_KIND_HEAD - 5] = 0;
    CHECK(ide_file_kind("a.txt", buf, sizeof buf) == IDE_KIND_BINARY);
}

// Feed the text whole and split at each byte; both must find the same.
static int scan_col(const char *text, char *path, int *line, int *col)
{
    ide_errscan *s = ide_errscan_new();
    const char *pp; int ln, cl, found, found2;
    size_t n = strlen(text);
    ide_errscan_feed(s, text, n);
    found = ide_errscan_result(s, &pp, &ln, &cl);
    if (found) { strcpy(path, pp); *line = ln; *col = cl; }
    for (size_t cut = 0; cut <= n; cut++) {
        ide_errscan_reset(s);
        ide_errscan_feed(s, text, cut);
        ide_errscan_feed(s, text + cut, n - cut);
        found2 = ide_errscan_result(s, &pp, &ln, &cl);
        CHECK(found2 == found);
        if (found2 && found) { CHECK(!strcmp(pp, path) && ln == *line && cl == *col); }
    }
    ide_errscan_free(s);
    return found;
}

static int scan(const char *text, char *path, int *line)
{
    int col;
    return scan_col(text, path, line, &col);
}

static void test_errscan_line(void)
{
    char path[64];
    int ln, cl;
    const char *m = "x.tl:3:5: bad";
    CHECK(ide_errscan_line(m, strlen(m), 0, path, sizeof path, &ln, &cl) && !strcmp(path, "x.tl") && ln == 3 && cl == 5);
    CHECK(ide_errscan_line(m, strlen(m), 12, path, sizeof path, &ln, &cl) && ln == 3);   // on the message
    const char *two = "lua: a.lua:4: oops\tb.lua:9: in main";
    size_t n = strlen(two);
    CHECK(ide_errscan_line(two, n, 7, path, sizeof path, &ln, &cl) && !strcmp(path, "a.lua") && ln == 4 && cl == -1);
    CHECK(ide_errscan_line(two, n, 25, path, sizeof path, &ln, &cl) && !strcmp(path, "b.lua") && ln == 9);
    CHECK(ide_errscan_line(two, n, 2, path, sizeof path, &ln, &cl) == 0);   // left of every location
    CHECK(ide_errscan_line("no location", 11, 3, path, sizeof path, &ln, &cl) == 0);
    CHECK(ide_errscan_line(m, strlen(m), 5, path, 4, &ln, &cl) == 0);   // path does not fit
}

static void test_errscan(void)
{
    char path[IDE_PATH_MAX]; int line = 0;
    CHECK(scan("lua: main.lua:3: attempt to call a nil value\n", path, &line));
    STREQ(path, "main.lua"); CHECK(line == 3);

    CHECK(scan("hello\nstack traceback:\n\tsub/a.lua:7: in function 'f'\nlua: main.lua:3: boom\n"
               "\t[C]: in ?\n", path, &line));
    STREQ(path, "main.lua"); CHECK(line == 3);

    CHECK(scan("lua: [string \"a.lua\"]:1: x\n", path, &line) == 0);
    CHECK(scan("\x1b[31mlua: \x1b[1m./sub/a.lua:12:\x1b[0m bad\n", path, &line));
    STREQ(path, "./sub/a.lua"); CHECK(line == 12);
    CHECK(scan("lua: main.lua: no digits\nlua: main.lua:x: nope\n", path, &line) == 0);
    CHECK(scan("print at x.lua:5:\n", path, &line));
    STREQ(path, "x.lua"); CHECK(line == 5);
    CHECK(scan("first.lua:1: x\nfirst.lua:2:\nsecond.lua:9: y\n", path, &line));
    STREQ(path, "first.lua"); CHECK(line == 1);   // the first match stays

    // a line over 512 bytes: the part after is ignored
    static char big[2000];
    memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = 0;
    memcpy(big + 600, " late.lua:4: x", 14);
    strcat(big, "\n");
    CHECK(scan(big, path, &line) == 0);

    ide_errscan *s = ide_errscan_new();
    const char *pp; int ln, cl;
    ide_errscan_feed(s, "lua: a.lua:2: x\n", 16);
    CHECK(ide_errscan_result(s, &pp, &ln, &cl) && ln == 2 && cl == -1);
    ide_errscan_reset(s);
    CHECK(ide_errscan_result(s, &pp, &ln, &cl) == 0);
    ide_errscan_feed(s, "lua: b.lua:5: x\n", 16);
    CHECK(ide_errscan_result(s, &pp, &ln, &cl) && ln == 5 && !strcmp(pp, "b.lua"));
    ide_errscan_free(s);

    // Teal: tl writes FILE:LINE:COLUMN: between lines of '=' and '-'; the first one stays
    int col = 0;
    CHECK(scan_col("========================================\n"
                   "2 errors:\n"
                   "main.tl:3:5: in local declaration: x: got string, expected number\n"
                   "sub/util.tl:10:12: unknown variable: y\n"
                   "----------------------------------------\n", path, &line, &col));
    STREQ(path, "main.tl"); CHECK(line == 3 && col == 5);
    CHECK(scan_col("x.tl:7: no column\n", path, &line, &col));
    STREQ(path, "x.tl"); CHECK(line == 7 && col == -1);
    CHECK(scan_col("lib/types.d.tl:2:1: syntax error\n", path, &line, &col));
    STREQ(path, "lib/types.d.tl"); CHECK(line == 2 && col == 1);
    CHECK(scan_col("main.tl:4:x: not a column\n", path, &line, &col));
    CHECK(line == 4 && col == -1);
    // tl run: a warning first, then a runtime error with a traceback; the "lua: " line wins
    CHECK(scan_col("main.tl:1:7: warning: unused variable z\nhi\n"
                   "lua: util.tl:9: attempt to index a nil value\nstack traceback:\n"
                   "\tutil.tl:9: in function 'f'\n\tmain.tl:2: in main chunk\n", path, &line, &col));
    STREQ(path, "util.tl"); CHECK(line == 9 && col == -1);
    CHECK(scan_col("\x1b[31mmain.tl:2:3:\x1b[0m bad\n", path, &line, &col));
    STREQ(path, "main.tl"); CHECK(line == 2 && col == 3);
    CHECK(scan("a.tl: no digits\n.tl:3: no name\n", path, &line));   // ".tl" alone is a name
    STREQ(path, ".tl"); CHECK(line == 3);
}

static void test_tree_sort(void)
{
    CHECK(!ide_tree_shown("") && !ide_tree_shown(".") && !ide_tree_shown("..")
          && !ide_tree_shown(".hidden") && ide_tree_shown("main.lua") && ide_tree_shown("a.b"));
    ide_entry e[] = { { "zeta.lua", false }, { "Sub", true }, { "alpha.lua", false },
                      { "lib", true }, { "Beta.c", false }, { "beta.c", false } };
    ide_tree_sort(e, 6);
    STREQ(e[0].name, "lib"); STREQ(e[1].name, "Sub");
    STREQ(e[2].name, "alpha.lua"); STREQ(e[3].name, "Beta.c"); STREQ(e[4].name, "beta.c");
    STREQ(e[5].name, "zeta.lua");
    CHECK(e[0].dir && e[1].dir && !e[2].dir);
    ide_tree_sort(e, 0);
}

static void test_tab_name(void)
{
    const char *p[] = { "/sd/p/main.lua", "/sd/p/sub/a.lua", "/sd/p/a.lua", "/b.lua" };
    char t[64];
    ide_tab_name(p, 4, 0, t, sizeof t); STREQ(t, "main.lua");
    ide_tab_name(p, 4, 1, t, sizeof t); STREQ(t, "a.lua - sub/");
    ide_tab_name(p, 4, 2, t, sizeof t); STREQ(t, "a.lua - p/");
    ide_tab_name(p, 4, 3, t, sizeof t); STREQ(t, "b.lua");
    const char *q[] = { "/b.lua", "/sd/b.lua" };
    ide_tab_name(q, 2, 0, t, sizeof t); STREQ(t, "b.lua - /");
    ide_tab_name(q, 2, 1, t, sizeof t); STREQ(t, "b.lua - sd/");
    ide_tab_name(q, 1, 0, t, sizeof t); STREQ(t, "b.lua");
}

static void test_text_fix(void)
{
    size_t bad;
    char *s = ide_text_fix("a\xC3\xA9" "b", 4, &bad);
    STREQ(s, "a\xC3\xA9" "b"); CHECK(bad == 0); free(s);
    s = ide_text_fix("a\0" "b\xFF" "c\xE2\x82", 7, &bad);
    STREQ(s, "a\xEF\xBF\xBD" "b\xEF\xBF\xBD" "c\xEF\xBF\xBD\xEF\xBF\xBD"); CHECK(bad == 4); free(s);
    s = ide_text_fix("\xED\xA0\x80", 3, &bad);   // a surrogate
    CHECK(bad == 3); free(s);
    s = ide_text_fix("", 0, &bad);
    STREQ(s, ""); CHECK(bad == 0); free(s);
}

static void test_proj_helpers(void)
{
    CHECK(ide_name_ok("demo") && ide_name_ok("a b") && ide_name_ok("ü"));
    CHECK(!ide_name_ok("") && !ide_name_ok(".") && !ide_name_ok("..") && !ide_name_ok("a/b"));
    CHECK(!ide_name_ok("a\nb"));
    char big[80];
    memset(big, 'x', 64); big[64] = 0;
    CHECK(!ide_name_ok(big));
    big[63] = 0;
    CHECK(ide_name_ok(big));

    char p[64];
    CHECK(ide_md_link_path("/sd/p/doc/a.md", "b.md", p, sizeof p) == 0); STREQ(p, "/sd/p/doc/b.md");
    CHECK(ide_md_link_path("/sd/p/doc/a.md", "../c.md#top", p, sizeof p) == 0); STREQ(p, "/sd/p/c.md");
    CHECK(ide_md_link_path("/sd/p/doc/a.md", "./x/./y.MD", p, sizeof p) == 0); STREQ(p, "/sd/p/doc/x/y.MD");
    CHECK(ide_md_link_path("/a.md", "b.md", p, sizeof p) == 0); STREQ(p, "/b.md");
    CHECK(ide_md_link_path("/a.md", "/abs/z.md", p, sizeof p) == 0); STREQ(p, "/abs/z.md");
    CHECK(ide_md_link_path("/a/b.md", "../../c.md", p, sizeof p) == 0); STREQ(p, "/c.md");
    CHECK(ide_md_link_path("/a.md", "http://x/y.md", p, sizeof p) == -1);
    CHECK(ide_md_link_path("/a.md", "mailto:x@y.md", p, sizeof p) == -1);
    CHECK(ide_md_link_path("/a.md", "img.png", p, sizeof p) == -1);
    CHECK(ide_md_link_path("/a.md", "#only", p, sizeof p) == -1);
    CHECK(ide_md_link_path("/a.md", "", p, sizeof p) == -1);
    CHECK(ide_md_link_path("/sd/p/a.md", "deep/deeper/deepest/file.md", p, 20) == -1);
}

static void test_seq(void)
{
    char line[64];
    const char *step;
    char *add[] = { "/sys/sh/git", "add", "-A", NULL };
    char *commit[] = { "/sys/sh/git", "commit", "-m", "a message", NULL };
    char *push[] = { "/sys/sh/git", "push", NULL };
    ide_seq s;

    // three commands, all exit 0: each runs, then "[exited 0]"
    ide_seq_init(&s, IDE_SEQ_GIT);
    CHECK(ide_seq_push(&s, "add", add) == 0 && ide_seq_push(&s, "commit", commit) == 0
          && ide_seq_push(&s, "push", push) == 0);
    char *more[] = { "x", NULL };
    errno = 0;
    CHECK(ide_seq_push(&s, "more", more) == -1 && errno == ENOSPC);   // full
    char *const *a = ide_seq_current(&s, &step);
    CHECK(a != NULL && !strcmp(a[1], "add") && !strcmp(step, "add") && a[3] == NULL);
    CHECK(ide_seq_exited(&s, 0, line, sizeof line) && line[0] == '\0');
    a = ide_seq_current(&s, &step);
    CHECK(a != NULL && !strcmp(a[3], "a message") && !strcmp(step, "commit"));
    CHECK(ide_seq_exited(&s, 0, line, sizeof line));
    a = ide_seq_current(&s, &step);
    CHECK(a != NULL && !strcmp(step, "push"));
    CHECK(!ide_seq_exited(&s, 0, line, sizeof line)); STREQ(line, "[exited 0]");
    CHECK(ide_seq_current(&s, NULL) == NULL);
    CHECK(!ide_seq_exited(&s, 0, line, sizeof line) && line[0] == '\0');
    ide_seq_free(&s);
    CHECK(s.n == 0 && s.kind == IDE_SEQ_GIT);

    // exit 1 at step 2 stops there
    ide_seq_init(&s, IDE_SEQ_GIT);
    ide_seq_push(&s, "add", add); ide_seq_push(&s, "commit", commit); ide_seq_push(&s, "push", push);
    CHECK(ide_seq_exited(&s, 0, line, sizeof line));
    CHECK(!ide_seq_exited(&s, 1, line, sizeof line)); STREQ(line, "[git failed: commit, exit 1]");
    CHECK(ide_seq_current(&s, NULL) == NULL);
    ide_seq_free(&s);

    // Play: one command, "[exited N]" whatever the code
    char *play[] = { "/sys/sh/lua", "main.lua", NULL };
    ide_seq_init(&s, IDE_SEQ_PLAY);
    CHECK(ide_seq_push(&s, "play", play) == 0);
    CHECK(!ide_seq_exited(&s, 3, line, sizeof line)); STREQ(line, "[exited 3]");
    ide_seq_free(&s);
    ide_seq_init(&s, IDE_SEQ_PLAY);
    ide_seq_push(&s, "play", play);
    CHECK(!ide_seq_exited(&s, 0, line, sizeof line)); STREQ(line, "[exited 0]");
    ide_seq_free(&s);

    // Check and Build: one command each, their own result lines
    char *check[] = { "/sys/sh/tl", "check", "a.tl", "b.d.tl", NULL };
    ide_seq_init(&s, IDE_SEQ_CHECK);
    ide_seq_push(&s, "check", check);
    CHECK(!ide_seq_exited(&s, 0, line, sizeof line)); STREQ(line, "[check passed]");
    ide_seq_free(&s);
    ide_seq_init(&s, IDE_SEQ_CHECK);
    ide_seq_push(&s, "check", check);
    CHECK(!ide_seq_exited(&s, 1, line, sizeof line)); STREQ(line, "[check failed]");
    ide_seq_free(&s);
    char *bld[] = { "/sys/sh/lua", "/sys/lualib/tl_build.lua", "--all", NULL };
    ide_seq_init(&s, IDE_SEQ_BUILD);
    ide_seq_push(&s, "build", bld);
    CHECK(!ide_seq_exited(&s, 0, line, sizeof line)); STREQ(line, "[build done]");
    ide_seq_free(&s);
    ide_seq_init(&s, IDE_SEQ_BUILD);
    ide_seq_push(&s, "build", bld);
    CHECK(!ide_seq_exited(&s, 1, line, sizeof line)); STREQ(line, "[build failed]");
    ide_seq_free(&s);

    // Play of Teal: build, then play; a failing build step reads "[build failed]"
    char *run[] = { "/sys/sh/lua", ".compiled/main.lua", NULL };
    ide_seq_init(&s, IDE_SEQ_PLAY);
    ide_seq_push(&s, "build", bld); ide_seq_push(&s, "play", run);
    CHECK(ide_seq_exited(&s, 0, line, sizeof line) && line[0] == '\0');
    CHECK(!ide_seq_exited(&s, 3, line, sizeof line)); STREQ(line, "[exited 3]");
    ide_seq_free(&s);
    ide_seq_init(&s, IDE_SEQ_PLAY);
    ide_seq_push(&s, "build", bld); ide_seq_push(&s, "play", run);
    CHECK(!ide_seq_exited(&s, 1, line, sizeof line)); STREQ(line, "[build failed]");
    CHECK(ide_seq_current(&s, NULL) == NULL);
    ide_seq_free(&s);

    // bad input
    char *empty[] = { NULL };
    errno = 0;
    CHECK(ide_seq_push(&s, "x", empty) == -1 && errno == EINVAL);
    CHECK(ide_seq_push(&s, "", play) == -1 && errno == EINVAL);
    char *many[IDE_SEQ_ARGS + 2];
    for (int i = 0; i < IDE_SEQ_ARGS + 1; i++)
        many[i] = "a";
    many[IDE_SEQ_ARGS + 1] = NULL;
    CHECK(ide_seq_push(&s, "many", many) == -1 && errno == E2BIG && s.n == 0);
    many[IDE_SEQ_ARGS] = NULL;
    CHECK(ide_seq_push(&s, "many", many) == 0 && s.n == 1);
    ide_seq_free(&s);
}

// A fake project for ide_tl_files: each folder's entries, "name/" for a folder.
static const struct { const char *dir; const char *names[8]; } fake_fs[] = {
    { "", { "main.tl", "util.tl", "types.d.tl", "main.lua", ".hidden.tl", ".git/", "lib/", "README.md" } },
    { "lib", { "z.tl", "a.tl", "deep/", "x.TL" } },
    { "lib/deep", { "m.d.tl", "n.tl" } },
    { ".git", { "bad.tl" } },
};
static int fake_fails;   // > 0: every read fails with EACCES

static int fake_read(const char *rel, ide_entry **out, size_t *n, void *user)
{
    int *reads = user;
    (*reads)++;
    if (fake_fails > 0) { errno = EACCES; return -1; }
    for (size_t d = 0; d < sizeof fake_fs / sizeof fake_fs[0]; d++) {
        if (strcmp(fake_fs[d].dir, rel)) continue;
        ide_entry *e = calloc(8, sizeof *e);
        size_t k = 0;
        for (; k < 8 && fake_fs[d].names[k] != NULL; k++) {
            size_t len = strlen(fake_fs[d].names[k]);
            e[k].dir = fake_fs[d].names[k][len - 1] == '/';
            if (e[k].dir) len--;
            e[k].name = malloc(len + 1);
            memcpy(e[k].name, fake_fs[d].names[k], len);
            e[k].name[len] = 0;
        }
        *out = e; *n = k;
        return 0;
    }
    errno = ENOENT;
    return -1;
}

static void test_tl_files(void)
{
    int reads = 0;
    char **v = NULL;
    int n = ide_tl_files(fake_read, &reads, true, &v);
    CHECK(n == 7 && reads == 3);   // .git never read; x.TL isn't Teal for tl
    if (n == 7) {
        STREQ(v[0], "lib/a.tl"); STREQ(v[1], "lib/deep/m.d.tl"); STREQ(v[2], "lib/deep/n.tl");
        STREQ(v[3], "lib/z.tl"); STREQ(v[4], "main.tl"); STREQ(v[5], "types.d.tl"); STREQ(v[6], "util.tl");
    }
    ide_tl_files_free(v, n);
    n = ide_tl_files(fake_read, &reads, false, &v);   // Build: no .d.tl
    CHECK(n == 5);
    if (n == 5) { STREQ(v[0], "lib/a.tl"); STREQ(v[1], "lib/deep/n.tl"); STREQ(v[3], "main.tl"); STREQ(v[4], "util.tl"); }
    ide_tl_files_free(v, n);
    fake_fails = 1;
    errno = 0;
    v = NULL;
    CHECK(ide_tl_files(fake_read, &reads, true, &v) == -1 && errno == EACCES && v == NULL);
    fake_fails = 0;
    // the limit: tl and the verb leave 38 files for one command
    CHECK(IDE_SEQ_ARGS - 2 == 38);
}

static void test_main_and_compiled(void)
{
    STREQ(ide_main_pick(true, true), "main.tl");
    STREQ(ide_main_pick(false, true), "main.lua");
    STREQ(ide_main_pick(true, false), "main.tl");
    CHECK(ide_main_pick(false, false) == NULL);
    char out[32];
    CHECK(ide_compiled_source(".compiled/main.lua", NULL, out, sizeof out)); STREQ(out, "main.tl");
    CHECK(ide_compiled_source("./.compiled/lib/x.lua", NULL, out, sizeof out)); STREQ(out, "lib/x.tl");
    CHECK(!ide_compiled_source("main.lua", NULL, out, sizeof out));
    CHECK(!ide_compiled_source("/abs/.compiled/x.lua", NULL, out, sizeof out));
    CHECK(!ide_compiled_source(".compiled/x.txt", NULL, out, sizeof out));
    CHECK(!ide_compiled_source(".compiled/.lua", NULL, out, sizeof out));
    CHECK(!ide_compiled_source(".compiled/abcdefghijklmnop/qrstuvwxyz.lua", NULL, out, 20));   // too small
    CHECK(ide_compiled_source(".compiled/abcdefghijklm.lua", NULL, out, 17));   // exactly fits
    CHECK(!ide_compiled_source(".compiled/abcdefghijklm.lua", NULL, out, 16));
    // 14.25c: the RAM build folder
    CHECK(ide_compiled_source("/tmp/ide/sd/p/lib/x.lua", "/tmp/ide/sd/p", out, sizeof out)); STREQ(out, "lib/x.tl");
    CHECK(ide_compiled_source(".compiled/main.lua", "/tmp/ide/sd/p", out, sizeof out)); STREQ(out, "main.tl");
    CHECK(!ide_compiled_source("/tmp/ide/sd/pq/x.lua", "/tmp/ide/sd/p", out, sizeof out));
    CHECK(!ide_compiled_source("/tmp/ide/sd/p/x.txt", "/tmp/ide/sd/p", out, sizeof out));
    CHECK(!ide_compiled_source("/tmp/ide/sd/p/lib/x.lua", NULL, out, sizeof out));
    CHECK(!ide_compiled_source("/tmp/ide/sd/p/lib/x.lua", ".compiled", out, sizeof out));
    char pd[32];
    CHECK(ide_play_dir("/sd/p", true, pd, sizeof pd) == 1); STREQ(pd, "/tmp/ide/sd/p");
    CHECK(ide_play_dir("/sd/p", false, pd, sizeof pd) == 0); STREQ(pd, ".compiled");
    CHECK(ide_play_dir("/sd/p", true, pd, 14) == 1);        // "/tmp/ide/sd/p" + NUL = 14
    CHECK(ide_play_dir("/sd/p", true, pd, 13) == 0); STREQ(pd, ".compiled");
    // The scanner finds the .compiled location of a runtime error
    char path[64]; int line, col;
    CHECK(scan_col("lua: ./.compiled/lib/x.lua:7: boom\n", path, &line, &col));
    STREQ(path, "./.compiled/lib/x.lua"); CHECK(line == 7);
}

static void test_porcelain(void)
{
    STREQ(ide_porcelain_conflict("UU main.lua"), "main.lua");
    STREQ(ide_porcelain_conflict("AA sub/a b.lua"), "sub/a b.lua");
    CHECK(ide_porcelain_conflict("DU x") != NULL && ide_porcelain_conflict("UD x") != NULL);
    CHECK(ide_porcelain_conflict(" M main.lua") == NULL);
    CHECK(ide_porcelain_conflict("?? new.lua") == NULL);
    CHECK(ide_porcelain_conflict("UU") == NULL && ide_porcelain_conflict("UU ") == NULL);
    CHECK(ide_porcelain_conflict("UUx main") == NULL);
}


static void test_defs(void)
{
    ide_defs d;
    ide_defs_init(&d);
    CHECK(ide_defs_add_line(&d, "3:9:3 rmod.tl:4:12") == 0 && d.n == 1);
    CHECK(d.v[0].line == 2 && d.v[0].col == 8 && d.v[0].len == 3 && d.v[0].dline == 3 && d.v[0].dcol == 11);
    STREQ(d.v[0].path, "rmod.tl");
    CHECK(ide_defs_add_line(&d, "10:1:1 /sd/my dir/a:b.lua:7:2") == 0);   // blanks and ':' in the path
    STREQ(d.v[1].path, "/sd/my dir/a:b.lua");
    CHECK(d.v[1].dline == 6 && d.v[1].dcol == 1);
    const char *bad[] = { "", "3:9 x.tl:1:1", "3:9:3", "3:9:3 x.tl", "3:9:3 x.tl:1", "3:9:3 :1:1", "0:9:3 x.tl:1:1",
                          "a:9:3 x.tl:1:1", "3:9:3 x.tl:1:z", "3:9:3 x.tl:1:1 extra", "3:9:3x x.tl:1:1" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        errno = 0;
        CHECK(ide_defs_add_line(&d, bad[i]) == -1 && errno == EINVAL);
    }
    CHECK(d.n == 2);
    // find: the first and last byte of a name, not the bytes around it
    CHECK(ide_defs_find(&d, 2, 8) == &d.v[0] && ide_defs_find(&d, 2, 10) == &d.v[0]);
    CHECK(ide_defs_find(&d, 2, 7) == NULL && ide_defs_find(&d, 2, 11) == NULL && ide_defs_find(&d, 3, 8) == NULL);
    ide_defs_free(&d);
    // parse: a malformed line is skipped, CRLF and a missing last newline are fine
    const char *out = "1:1:2 a.tl:1:1\nbroken\r\n\n2:5:1 b.tl:3:4\r\n3:1:1 c.tl:1:1";
    CHECK(ide_defs_parse(&d, out, strlen(out)) == 3 && d.n == 3);
    STREQ(d.v[1].path, "b.tl");
    ide_defs_free(&d);
}

static bool dscan(const char *text, const char *w, int before, int *l, int *c)
{
    return ide_defscan_find(text, strlen(text), w, before, l, c);
}

static void test_defscan(void)
{
    char w[32];
    int l, c;
    // the word under a position
    CHECK(ide_defscan_word("  foo_1.bar(x)", 14, 2, w, sizeof w) == 5 && !strcmp(w, "foo_1"));
    CHECK(ide_defscan_word("  foo_1.bar(x)", 14, 8, w, sizeof w) == 3 && !strcmp(w, "bar"));
    CHECK(ide_defscan_word("  foo_1.bar(x)", 14, 5, w, sizeof w) == 5);                        // inside
    CHECK(ide_defscan_word("  foo_1.bar(x)", 14, 6, w, sizeof w) == 5);                        // just past the end
    CHECK(ide_defscan_word("a  b", 4, 1, w, sizeof w) == 1 && !strcmp(w, "a"));
    CHECK(ide_defscan_word("a + 12", 6, 5, w, sizeof w) == 0);                                  // a number
    CHECK(ide_defscan_word("a + b", 5, 3, w, sizeof w) == 0 && ide_defscan_word("", 0, 0, w, sizeof w) == 0);
    CHECK(ide_defscan_word("abcdef", 6, 1, w, 4) == 0);                                         // doesn't fit
    // each pattern
    CHECK(dscan("local function f() end", "f", -1, &l, &c) && l == 0 && c == 15);
    CHECK(dscan("  function f()\nend", "f", -1, &l, &c) && l == 0 && c == 11);
    CHECK(dscan("function M.f()\nend", "f", -1, &l, &c) && c == 11);
    CHECK(dscan("function a.b:f()\nend", "f", -1, &l, &c) && c == 13);
    CHECK(!dscan("function M.f()\nend", "M", -1, &l, &c));   // only the last component is defined
    CHECK(dscan("local x = 1", "x", -1, &l, &c) && c == 6);
    CHECK(dscan("local a, b <const>, x = 1", "x", -1, &l, &c) && c == 20);
    CHECK(dscan("local a, b = 1", "b", -1, &l, &c) && c == 9);
    CHECK(dscan("x = 1", "x", -1, &l, &c) && c == 0);
    CHECK(dscan("a, x = f()", "x", -1, &l, &c) && c == 3);
    CHECK(!dscan("x == 1", "x", -1, &l, &c) && !dscan("print(x)", "x", -1, &l, &c) && !dscan("x.y = 1", "y", -1, &l, &c));
    CHECK(dscan("local record R\nend", "R", -1, &l, &c) && c == 13);
    CHECK(dscan("local enum E\n  \"a\"\nend", "E", -1, &l, &c) && c == 11);
    CHECK(dscan("local type T = integer", "T", -1, &l, &c) && c == 11);
    CHECK(dscan("global G: integer", "G", -1, &l, &c) && c == 7);
    CHECK(dscan("global function g()\nend", "g", -1, &l, &c) && c == 16);
    CHECK(dscan("global record GR\nend", "GR", -1, &l, &c) && c == 14);
    CHECK(dscan("record R\n  record Inner\n  end\nend", "Inner", -1, &l, &c) && l == 1 && c == 9);
    CHECK(dscan("local interface I\nend", "I", -1, &l, &c) && c == 16);
    CHECK(!dscan("localx = 1", "x", -1, &l, &c));
    // record fields: only inside a record body
    const char *rec = "local record R\n  name: string\n  size = 3\n  inner: record\n    deep: integer\n  end\nend\nname: foo()\n";
    CHECK(dscan(rec, "name", -1, &l, &c) && l == 1 && c == 2);
    CHECK(dscan(rec, "size", -1, &l, &c) && l == 2);
    CHECK(dscan(rec, "deep", -1, &l, &c) && l == 4);
    CHECK(!dscan("name: foo()\n", "name", -1, &l, &c));
    CHECK(!dscan("local record R\n  a: integer\nend\nb: x\n", "b", -1, &l, &c));    // after the end
    CHECK(!dscan("record R end\nb: x\n", "b", -1, &l, &c));                          // one-line record opens nothing
    CHECK(!dscan("a::b\n", "a", -1, &l, &c));
    // comments and long strings are skipped
    CHECK(!dscan("-- local x = 1\n", "x", -1, &l, &c));
    CHECK(!dscan("--[[\nlocal x = 1\n]]\n", "x", -1, &l, &c));
    CHECK(dscan("--[[\nlocal x = 1\n]] local y = 1\nlocal x = 2\n", "x", -1, &l, &c) && l == 3);
    CHECK(!dscan("local s = [==[\nlocal x = 1\n]]\nlocal x = 1\n]==]\n", "x", -1, &l, &c));
    CHECK(dscan("local s = \"[[\"\nlocal x = 1\n", "x", -1, &l, &c) && l == 1);   // [[ in a string is no bracket
    CHECK(dscan("--[==[ a ]==] local k\nlocal x\n", "x", -1, &l, &c) && l == 1);
    // nearest above the line, else the first
    const char *two = "local x = 1\nprint(x)\nlocal x = 2\nprint(x)\nlocal x = 3\n";
    CHECK(dscan(two, "x", 4, &l, &c) && l == 2);
    CHECK(dscan(two, "x", 2, &l, &c) && l == 0);
    CHECK(!dscan(two, "x", 0, &l, &c));
    CHECK(dscan(two, "x", -1, &l, &c) && l == 0);
    CHECK(dscan("print(f())\nfunction f() end", "f", -1, &l, &c) && l == 1);
    CHECK(!dscan("local x", "", -1, &l, &c) && !dscan("", "x", -1, &l, &c));
}

int main(void)
{
    test_recent(); test_conf(); test_kind(); test_errscan(); test_errscan_line(); test_tl_files();
    test_tree_sort(); test_tab_name(); test_text_fix();
    test_proj_helpers(); test_seq(); test_main_and_compiled(); test_porcelain();
    test_defs(); test_defscan();
    printf("test_ide: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
