// Host tests for the text theme store (sdk/ui/ui_texttheme.c, task 18.7.1a) on scratch folders.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ace/config.h"
#include "ui_internal.h"
#include "ui_theme.h"

// A tiny stand-in for the system's settings: one value, <prog>.text_theme of "prog".
static char setting[64];
static char setting_prog[32];
int ace_config_get(const char *section, const char *key, const char *dflt, char *buf, size_t size)
{
    const char *v = (strcmp(section, setting_prog) == 0 && strcmp(key, "text_theme") == 0 && setting[0])
                        ? setting : dflt;
    snprintf(buf, size, "%s", v);
    return 0;
}
int ace_config_set(const char *section, const char *key, const char *value)
{
    assert(strcmp(key, "text_theme") == 0);
    snprintf(setting_prog, sizeof setting_prog, "%s", section);
    snprintf(setting, sizeof setting, "%s", value);
    return 0;
}

static void quiet(bool on)
{
    static int saved = -1;
    fflush(stderr);
    if (on) {
        saved = dup(2);
        int null = open("/dev/null", O_WRONLY);
        assert(saved >= 0 && null >= 0);
        dup2(null, 2);
        close(null);
    } else {
        dup2(saved, 2);
        close(saved);
    }
}

static char root[64], sysd[96], sdd[96];

static void put(const char *dir, const char *name, const char *text)
{
    char path[160];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fputs(text, f);
    fclose(f);
}

static void fresh(void)
{
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    assert(system(cmd) == 0);
    snprintf(sysd, sizeof sysd, "%s/sys", root);
    snprintf(sdd, sizeof sdd, "%s/sd/etc/textthemes", root);   // not made: save must
    assert(mkdir(root, 0777) == 0 && mkdir(sysd, 0777) == 0);
    ui__theme_set_dirs(sysd, sdd);
    setting[0] = '\0';
}

static void test_parse(void)
{
    ui_text_theme t = { .bg = 9 };
    strcpy(t.name, "keep");
    const char *text =
        "# comment\n; other\n[wm]\nbg = 3\n[text]\n bg = 1 \nfg=2\nlink = 3\nlink_off = 10\nheading = 4\n"
        "code_bg = 5\ndim = 6\nsel_bg = 7\nsel_fg = 8\nbold = 9\nitalic = none\n"
        "font = /sd/fonts/x-6x10.fvf\nmargin = 32\nspacing = 8\n[other]\nbg = 99\n";
    assert(ui_theme_parse(text, &t) == 0);
    assert(t.bg == 1 && t.fg == 2 && t.link == 3 && t.link_off == 10 && t.heading == 4 && t.code_bg == 5);
    // A theme without link_off (older files) keeps what was there.
    ui_text_theme old = { .link_off = 5 };
    assert(ui_theme_parse("[text]\nlink = 2\n", &old) == 0 && old.link == 2 && old.link_off == 5);
    assert(t.dim == 6 && t.sel_bg == 7 && t.sel_fg == 8 && t.bold == 9 && t.italic == -1);
    assert(strcmp(t.font, "/sd/fonts/x-6x10.fvf") == 0 && t.margin == 32 && t.spacing == 8);
    assert(strcmp(t.name, "keep") == 0);

    // Bad lines are skipped and counted; the rest still applies; keys left out stay.
    t.bg = 9;
    t.fg = 9;
    quiet(true);
    int skipped = ui_theme_parse("[text]\nbg = 16\nfg = -1\nnope = 1\nbold = 16\nmargin = 33\n"
                                 "spacing = 9\nfont = fixed\nfont = 5\nlink\nlink = 2x\ndim = 4\n"
                                 "[broken\nbg = 2\n", &t);
    quiet(false);
    assert(skipped == 11);
    assert(t.bg == 9 && t.fg == 9 && t.dim == 4 && t.margin == 32);
    quiet(true);
    assert(ui_theme_parse(NULL, &t) == -1 && errno == EINVAL);
    quiet(false);
    // No [text] header: nothing applies.
    assert(ui_theme_parse("bg = 2\n", &t) == 0 && t.bg == 9);
    // A last line with no newline, and CRLF.
    assert(ui_theme_parse("[text]\r\nbg = 2\r\nfg = 3", &t) == 0 && t.bg == 2 && t.fg == 3);
}

static void test_format(void)
{
    ui_text_theme a = { .bg = 15, .fg = 0, .link = 1, .link_off = 11, .heading = 2, .code_bg = 3, .dim = 4,
                        .sel_bg = 5, .sel_fg = 6, .bold = 7, .italic = -1, .margin = 12, .spacing = 3 };
    strcpy(a.name, "mine");
    strcpy(a.font, "/sys/fonts/terminus-10x20.fvf");
    char out[600];
    int n = ui_theme_format(&a, out, sizeof out);
    assert(n > 0 && (size_t)n == strlen(out));
    ui_text_theme b = { 0 };
    assert(ui_theme_parse(out, &b) == 0);
    assert(strstr(out, "\nlink_off = 11\n") != NULL);
    assert(b.bg == 15 && b.fg == 0 && b.link == 1 && b.link_off == 11 && b.heading == 2 && b.code_bg == 3 && b.dim == 4);
    assert(b.sel_bg == 5 && b.sel_fg == 6 && b.bold == 7 && b.italic == -1 && b.margin == 12 && b.spacing == 3);
    assert(strcmp(b.font, a.font) == 0);
    quiet(true);
    assert(ui_theme_format(&a, out, 20) == -1 && errno == ENOSPC);
    quiet(false);
}

static void test_names(void)
{
    assert(ui_theme_name_ok("dark") && ui_theme_name_ok("a-b_c9") && ui_theme_name_ok("x"));
    assert(!ui_theme_name_ok("") && !ui_theme_name_ok(NULL) && !ui_theme_name_ok("Dark"));
    assert(!ui_theme_name_ok("a b") && !ui_theme_name_ok("a/b") && !ui_theme_name_ok("a.b"));
    assert(ui_theme_name_ok("abcdefghijklmnopqrstuvwxyz01234"));    // 31
    assert(!ui_theme_name_ok("abcdefghijklmnopqrstuvwxyz012345"));  // 32
}

static void test_files(void)
{
    fresh();
    put(sysd, "light.conf", "[text]\nbg = 15\nfg = 0\n");
    put(sysd, "dark.conf", "[text]\nbg = 0\nfg = 15\n");
    put(sysd, "Bad Name.conf", "[text]\n");
    put(sysd, "notes.txt", "x");
    char names[8][UI_THEME_NAME_MAX];
    assert(ui_theme_list(names, 8) == 2);   // no SD folder yet
    assert(strcmp(names[0], "dark") == 0 && strcmp(names[1], "light") == 0);
    assert(ui_theme_is_builtin("dark") && !ui_theme_is_builtin("mine") && !ui_theme_is_builtin("A"));

    ui_text_theme t;
    assert(ui_theme_load("dark", &t) == 0 && t.bg == 0 && t.fg == 15 && strcmp(t.name, "dark") == 0);
    assert(t.margin == 4 && strcmp(t.font, "0") == 0 && t.bold == -1);   // defaults under the file
    quiet(true);
    assert(ui_theme_load("nope", &t) == -1 && errno == ENOENT);
    assert(ui_theme_load("../x", &t) == -1 && errno == EINVAL);
    assert(ui_theme_delete("dark") == -1 && errno == EPERM);
    assert(ui_theme_delete("nope") == -1 && errno == ENOENT);
    quiet(false);

    // Save: makes the folders; a theme of mine, and one that shadows a built-in.
    strcpy(t.name, "mine");
    t.bg = 6;
    t.bold = 12;
    assert(ui_theme_save(&t) == 0);
    strcpy(t.name, "dark");
    t.bg = 5;
    assert(ui_theme_save(&t) == 0);
    quiet(true);
    strcpy(t.name, "Bad");
    assert(ui_theme_save(&t) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_theme_list(names, 8) == 3);   // dark (once), light, mine
    assert(strcmp(names[0], "dark") == 0 && strcmp(names[1], "light") == 0 && strcmp(names[2], "mine") == 0);
    assert(ui_theme_list(names, 2) == 2);   // cut at max
    assert(ui_theme_load("mine", &t) == 0 && t.bg == 6 && t.bold == 12);
    assert(ui_theme_load("dark", &t) == 0 && t.bg == 5);   // mine shadows the built-in
    assert(ui_theme_is_builtin("dark"));
    // Delete mine; deleting the shadow shows the built-in again.
    assert(ui_theme_delete("mine") == 0 && ui_theme_delete("dark") == 0);
    assert(ui_theme_load("dark", &t) == 0 && t.bg == 0);
    assert(ui_theme_list(names, 8) == 2);
}

static void test_for(void)
{
    fresh();
    ui_text_theme t;
    put(sysd, "light.conf", "[text]\nbg = 15\n");
    put(sysd, "dark.conf", "[text]\nbg = 0\n");
    assert(ui_theme_for("notepad", "light", &t) == 0 && strcmp(t.name, "light") == 0);
    assert(ui_theme_for("term", "dark", &t) == 0 && strcmp(t.name, "dark") == 0);
    assert(ui_theme_set_for("term", "light") == 0 && strcmp(setting_prog, "term") == 0);
    assert(ui_theme_for("term", "dark", &t) == 0 && strcmp(t.name, "light") == 0);
    // A missing theme falls back to the default, then to light, then to the compiled-in one.
    quiet(true);
    assert(ui_theme_set_for("term", "gone") == 0);
    assert(ui_theme_for("term", "dark", &t) == 0 && strcmp(t.name, "dark") == 0 && t.bg == 0);
    assert(ui_theme_for("term", "green", &t) == 0 && strcmp(t.name, "light") == 0);
    char path[160];
    snprintf(path, sizeof path, "%s/light.conf", sysd);
    unlink(path);
    snprintf(path, sizeof path, "%s/dark.conf", sysd);
    unlink(path);
    assert(ui_theme_for("term", "dark", &t) == 0 && strcmp(t.name, "light") == 0 && t.bg == 15 && t.margin == 4);
    assert(ui_theme_for("a b", "dark", &t) == -1 && errno == EINVAL);
    assert(ui_theme_for("term", "Dark", &t) == -1 && errno == EINVAL);
    assert(ui_theme_set_for("term", "Bad") == -1 && errno == EINVAL);
    assert(ui_theme_set_for("", "dark") == -1 && errno == EINVAL);
    quiet(false);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/ui_theme_test_%d", (int)getpid());
    test_parse();
    test_format();
    test_names();
    test_files();
    test_for();
    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    assert(system(cmd) == 0);
    puts("ok");
    return 0;
}
