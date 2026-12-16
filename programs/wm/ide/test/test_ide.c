// Host tests of the IDE core: .project, recent list, file kinds, error scanner, run queue.
#include "../ide_conf.h"
#include "../ide_errscan.h"
#include "../ide_kind.h"
#include "../ide_project.h"
#include "../ide_recent.h"
#include "../ide_seq.h"
#include "../ide_util.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) CHECK(!strcmp((a), (b)))

static void parse(ide_project *p, const char *t)
{
    ide_project_init(p);
    CHECK(ide_project_parse(p, t, strlen(t), "t") == 0);
}

static void test_project(void)
{
    ide_project p;
    ide_project_init(&p);
    STREQ(p.main, "main.lua"); STREQ(p.args, ""); CHECK(p.active == -1 && p.ntabs == 0);
    ide_project_free(&p);

    parse(&p, "");
    STREQ(p.main, "main.lua"); CHECK(p.nextra == 0);
    char *s = ide_project_format(&p);
    STREQ(s, "main = main.lua\nargs = \n");
    free(s); ide_project_free(&p);

    const char *full = "main = app/run.lua\nargs = -v x\ntab = a.lua\ntab = sub/b.c\nactive = 1\n"
                       "expanded = sub\nexpanded = sub/deep\n# a comment\n\ncolor = red\n";
    parse(&p, full);
    STREQ(p.main, "app/run.lua"); STREQ(p.args, "-v x");
    CHECK(p.ntabs == 2 && p.active == 1 && p.nexpanded == 2 && p.nextra == 3);
    STREQ(p.tabs[1], "sub/b.c"); STREQ(p.expanded[1], "sub/deep");
    s = ide_project_format(&p);
    STREQ(s, full);
    free(s); ide_project_free(&p);

    // blanks and CRLF; repeated main
    parse(&p, "  main   =   one.lua  \r\nmain=two.lua\r\n\ttab =  x.lua \r\nactive=0");
    STREQ(p.main, "two.lua"); CHECK(p.ntabs == 1 && p.active == 0);
    STREQ(p.tabs[0], "x.lua");
    ide_project_free(&p);

    // bad paths dropped
    char longp[400];
    memset(longp, 'a', sizeof longp - 1); longp[sizeof longp - 1] = 0;
    char text[1024];
    snprintf(text, sizeof text, "tab = /abs\ntab = ../x\ntab = a/../../b\ntab = %s\nmain = ../m.lua\ntab = ok/..x\n", longp);
    fprintf(stderr, "(expected warnings follow)\n");
    parse(&p, text);
    CHECK(p.ntabs == 1); STREQ(p.tabs[0], "ok/..x"); STREQ(p.main, "main.lua"); CHECK(p.nextra == 0);
    ide_project_free(&p);

    // active out of range / not a number / before the tabs
    parse(&p, "tab = a\nactive = 5\n");
    CHECK(p.active == -1); ide_project_free(&p);
    parse(&p, "active = 1\ntab = a\ntab = b\n");
    CHECK(p.active == 1); ide_project_free(&p);
    parse(&p, "tab = a\nactive = x\n");
    CHECK(p.active == -1); ide_project_free(&p);

    // a line without '=' is kept
    parse(&p, "garbage\n");
    CHECK(p.nextra == 1); STREQ(p.extra[0], "garbage"); ide_project_free(&p);

    ide_project_init(&p);
    CHECK(ide_project_add_tab(&p, "x.lua") == 0 && ide_project_add_tab(&p, "/x") == -1);
    CHECK(ide_project_add_expanded(&p, "d") == 0 && p.ntabs == 1 && p.nexpanded == 1);
    ide_project_free(&p);
}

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
    CHECK(d.font == 0 && d.tab_width == 4 && d.tab_spaces && !d.vi && d.auto_indent);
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
    CHECK(c.tab_width == 4 && c.font == 0 && !c.vi && c.color[3] == -1 && !c.tree_right);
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
    z.vi = true; z.font = 2;
    CHECK(ide_conf_save(&z, &d, &fops, &failed) == -1 && failed != NULL && !strcmp(failed, "vi"));
    CHECK(ide_conf_default_color(1) == 3 && ide_conf_default_color(99) == 0);
}

static void test_kind(void)
{
    CHECK(ide_file_kind("a.lua", "x", 1) == IDE_KIND_LUA);
    CHECK(ide_file_kind("dir.d/A.LUA", "x", 1) == IDE_KIND_LUA);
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
static int scan(const char *text, char *path, int *line)
{
    ide_errscan *s = ide_errscan_new();
    const char *pp; int ln, found, found2;
    size_t n = strlen(text);
    ide_errscan_feed(s, text, n);
    found = ide_errscan_result(s, &pp, &ln);
    if (found) { strcpy(path, pp); *line = ln; }
    for (size_t cut = 0; cut <= n; cut++) {
        ide_errscan_reset(s);
        ide_errscan_feed(s, text, cut);
        ide_errscan_feed(s, text + cut, n - cut);
        found2 = ide_errscan_result(s, &pp, &ln);
        CHECK(found2 == found);
        if (found2 && found) { CHECK(!strcmp(pp, path) && ln == *line); }
    }
    ide_errscan_free(s);
    return found;
}

static void test_errscan(void)
{
    char path[IDE_PATH_MAX]; int line = 0;
    CHECK(scan("lua: main.lua:3: attempt to call a nil value\n", path, &line));
    STREQ(path, "main.lua"); CHECK(line == 3);

    CHECK(scan("hello\nstack traceback:\n\tsub/a.lua:7: in function 'f'\nlua: main.lua:3: boom\n"
               "\t[C]: in ?\n", path, &line));
    STREQ(path, "main.lua"); CHECK(line == 3);

    CHECK(scan("\t[C]: in ?\n\t[string \"x\"]:1: in main chunk\n", path, &line) == 0);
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
    const char *pp; int ln;
    ide_errscan_feed(s, "lua: a.lua:2: x\n", 16);
    CHECK(ide_errscan_result(s, &pp, &ln) && ln == 2);
    ide_errscan_reset(s);
    CHECK(ide_errscan_result(s, &pp, &ln) == 0);
    ide_errscan_feed(s, "lua: b.lua:5: x\n", 16);
    CHECK(ide_errscan_result(s, &pp, &ln) && ln == 5 && !strcmp(pp, "b.lua"));
    ide_errscan_free(s);
}

static void test_tree_sort(void)
{
    CHECK(!ide_tree_shown("") && !ide_tree_shown(".") && !ide_tree_shown("..")
          && !ide_tree_shown(".hidden") && ide_tree_shown(".project") && ide_tree_shown("main.lua") && ide_tree_shown("a.b"));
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

    char out[32];
    CHECK(ide_rel_path("/sd/p", "/sd/p/a/b.lua", out, sizeof out) == 0); STREQ(out, "a/b.lua");
    CHECK(ide_rel_path("/sd/p", "/sd/p", out, sizeof out) == 0); STREQ(out, "");
    CHECK(ide_rel_path("/sd/p", "/sd/pq/a", out, sizeof out) == -1);
    CHECK(ide_rel_path("/sd/p", "/sd/other", out, sizeof out) == -1);
    CHECK(ide_rel_path("/sd/p", "/sd/p/0123456789012345678901234567890123", out, sizeof out) == -1);
    CHECK(ide_rel_path("", "/a", out, sizeof out) == 0); STREQ(out, "a");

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

static void test_split_args(void)
{
    char a[] = "  one two\t three  ", b[] = "", c[] = "x y z";
    char *w[8];
    CHECK(ide_split_args(a, w, 2) == 3);
    STREQ(w[0], "one"); STREQ(w[1], "two");
    CHECK(ide_split_args(b, w, 2) == 0);
    CHECK(ide_split_args(c, w, 8) == 3);
    STREQ(w[2], "z");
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

int main(void)
{
    test_project(); test_recent(); test_conf(); test_kind(); test_errscan();
    test_tree_sort(); test_tab_name(); test_text_fix();
    test_proj_helpers(); test_split_args(); test_seq(); test_porcelain();
    printf("test_ide: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
