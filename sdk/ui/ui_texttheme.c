// Text themes (ui_theme.h, task 18.7.1a): the files, the parser and the per-program setting.
// (ui_theme.c is the widgets' color roles, a different thing.)
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ace/config.h"
#include "ui_internal.h"
#include "ui_theme.h"

#define SYS_DIR_DEFAULT "/sys/etc/textthemes"
#define SD_DIR_DEFAULT  "/sd/etc/textthemes"
#define FILE_MAX 4096

static const char *sys_dir = SYS_DIR_DEFAULT;
static const char *sd_dir = SD_DIR_DEFAULT;

// Tests point the two folders at scratch ones (NULL: the real ones).
void ui__theme_set_dirs(const char *sys, const char *sd)
{
    sys_dir = sys != NULL ? sys : SYS_DIR_DEFAULT;
    sd_dir = sd != NULL ? sd : SD_DIR_DEFAULT;
}

// The built-in "light", compiled in: the last fallback, and the base a parse starts from.
static void defaults(ui_text_theme *t)
{
    *t = (ui_text_theme){ .bg = 15, .fg = 0, .link = 1, .link_off = 5, .heading = 0, .code_bg = 7,
                          .dim = 5, .sel_bg = 3, .sel_fg = 15, .bold = -1, .italic = -1, .margin = 4 };
    strcpy(t->name, "light");
    strcpy(t->font, "0");
}

bool ui_theme_name_ok(const char *name)
{
    if (name == NULL || name[0] == '\0')
        return false;
    size_t n = 0;
    for (const char *p = name; *p != '\0'; p++, n++)
        if (!(islower((unsigned char)*p) || isdigit((unsigned char)*p) || *p == '_' || *p == '-'))
            return false;
    return n < UI_THEME_NAME_MAX;
}

// ---- Parse and format ------------------------------------------------------------

// A whole decimal number in lo..hi.
static bool number(const char *s, int lo, int hi, int *out)
{
    if (!isdigit((unsigned char)s[0]))
        return false;
    long v = 0;
    for (; *s != '\0'; s++) {
        if (!isdigit((unsigned char)*s))
            return false;
        v = v * 10 + (*s - '0');
        if (v > hi)
            return false;
    }
    if (v < lo)
        return false;
    *out = (int)v;
    return true;
}

static bool font_name_ok(const char *s)
{
    size_t n = strlen(s);
    if (n == 0 || n >= UI_FONT_NAME_MAX)
        return false;
    return (n == 1 && s[0] >= '0' && s[0] <= '4') || s[0] == '/';
}

// Sets one key. false: unknown key or bad value.
static bool set_key(ui_text_theme *t, const char *key, const char *val)
{
    static const struct { const char *name; size_t off; } colors[] = {
        { "bg", offsetof(ui_text_theme, bg) },           { "fg", offsetof(ui_text_theme, fg) },
        { "link", offsetof(ui_text_theme, link) },       { "link_off", offsetof(ui_text_theme, link_off) },
        { "heading", offsetof(ui_text_theme, heading) },
        { "code_bg", offsetof(ui_text_theme, code_bg) }, { "dim", offsetof(ui_text_theme, dim) },
        { "sel_bg", offsetof(ui_text_theme, sel_bg) },   { "sel_fg", offsetof(ui_text_theme, sel_fg) },
    };
    for (size_t i = 0; i < sizeof colors / sizeof colors[0]; i++)
        if (strcmp(key, colors[i].name) == 0)
            return number(val, 0, 15, (int *)((char *)t + colors[i].off));
    if (strcmp(key, "bold") == 0 || strcmp(key, "italic") == 0) {
        int *dst = key[0] == 'b' ? &t->bold : &t->italic;
        if (strcmp(val, "none") == 0) {
            *dst = -1;
            return true;
        }
        return number(val, 0, 15, dst);
    }
    if (strcmp(key, "font") == 0) {
        if (!font_name_ok(val))
            return false;
        snprintf(t->font, sizeof t->font, "%s", val);
        return true;
    }
    if (strcmp(key, "margin") == 0)
        return number(val, 0, 32, &t->margin);
    if (strcmp(key, "spacing") == 0)
        return number(val, 0, 8, &t->spacing);
    return false;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = '\0';
    return s;
}

int ui_theme_parse(const char *text, ui_text_theme *t)
{
    if (text == NULL || t == NULL)
        return ui__fail("ui_theme_parse", EINVAL, "no text or no theme");
    int skipped = 0, lineno = 0;
    bool in_text = false;
    while (*text != '\0') {
        const char *nl = strchr(text, '\n');
        size_t len = nl != NULL ? (size_t)(nl - text) : strlen(text);
        char line[256];
        snprintf(line, sizeof line, "%.*s", (int)(len < sizeof line - 1 ? len : sizeof line - 1), text);
        text += len + (nl != NULL);
        lineno++;
        char *s = trim(line);
        if (*s == '\0' || *s == '#' || *s == ';')
            continue;
        if (*s == '[') {
            char *close = strchr(s, ']');
            if (close == NULL) {
                ui__fail("ui_theme_parse", EINVAL, "line %d: no ']' in \"%s\"", lineno, s);
                skipped++;
                in_text = false;
            } else {
                *close = '\0';
                in_text = strcmp(trim(s + 1), "text") == 0;
            }
            continue;
        }
        if (!in_text)
            continue;
        char *eq = strchr(s, '=');
        if (eq == NULL) {
            ui__fail("ui_theme_parse", EINVAL, "line %d: no '=' in \"%s\"", lineno, s);
            skipped++;
            continue;
        }
        *eq = '\0';
        char *key = trim(s), *val = trim(eq + 1);
        if (!set_key(t, key, val)) {
            ui__fail("ui_theme_parse", EINVAL, "line %d: bad key or value \"%s = %s\"", lineno, key, val);
            skipped++;
        }
    }
    return skipped;
}

int ui_theme_format(const ui_text_theme *t, char *out, size_t n)
{
    if (t == NULL || out == NULL || n == 0)
        return ui__fail("ui_theme_format", EINVAL, "no theme or no room");
    char b[16], i[16];
    if (t->bold < 0)
        strcpy(b, "none");
    else
        snprintf(b, sizeof b, "%d", t->bold);
    if (t->italic < 0)
        strcpy(i, "none");
    else
        snprintf(i, sizeof i, "%d", t->italic);
    int len = snprintf(out, n,
                       "# Text theme %s (View > Theme...). Colors are palette indices 0-15.\n"
                       "[text]\nbg = %d\nfg = %d\nlink = %d\nlink_off = %d\nheading = %d\ncode_bg = %d\ndim = %d\n"
                       "sel_bg = %d\nsel_fg = %d\nbold = %s\nitalic = %s\nfont = %s\nmargin = %d\n"
                       "spacing = %d\n",
                       t->name, t->bg, t->fg, t->link, t->link_off, t->heading, t->code_bg, t->dim, t->sel_bg,
                       t->sel_fg, b, i, t->font, t->margin, t->spacing);
    if (len < 0 || (size_t)len >= n) {
        out[0] = '\0';
        return ui__fail("ui_theme_format", ENOSPC, "theme \"%s\" needs %d bytes, have %zu", t->name,
                        len, n);
    }
    return len;
}

// ---- Files -----------------------------------------------------------------------

static bool path_of(char *out, size_t n, const char *dir, const char *name)
{
    return snprintf(out, n, "%s/%s.conf", dir, name) < (int)n;
}

static bool exists(const char *dir, const char *name)
{
    char path[160];
    struct stat st;
    return path_of(path, sizeof path, dir, name) && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool ui_theme_is_builtin(const char *name)
{
    return ui_theme_name_ok(name) && exists(sys_dir, name);
}

static int by_name(const void *a, const void *b)
{
    return strcmp(a, b);
}

// Appends dir's NAME.conf names (valid ones) to names[*count] (stops at max).
static void add_dir(const char *dir, char (*names)[UI_THEME_NAME_MAX], int *count, int max)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return;
    struct dirent *e;
    while (*count < max && (e = readdir(d)) != NULL) {
        size_t len = strlen(e->d_name);
        if (len <= 5 || strcmp(e->d_name + len - 5, ".conf") != 0 || len - 5 >= UI_THEME_NAME_MAX)
            continue;
        char name[UI_THEME_NAME_MAX];
        snprintf(name, sizeof name, "%.*s", (int)(len - 5), e->d_name);
        if (!ui_theme_name_ok(name))
            continue;
        bool dup = false;
        for (int i = 0; i < *count && !dup; i++)
            dup = strcmp(names[i], name) == 0;
        if (!dup)
            strcpy(names[(*count)++], name);
    }
    closedir(d);
}

int ui_theme_list(char (*names)[UI_THEME_NAME_MAX], int max)
{
    int count = 0;
    if (names == NULL || max <= 0)
        return 0;
    add_dir(sys_dir, names, &count, max);
    add_dir(sd_dir, names, &count, max);
    qsort(names, (size_t)count, UI_THEME_NAME_MAX, by_name);
    return count;
}

// Reads a file into text (FILE_MAX bytes); 0, or -1 with errno (EFBIG: too long).
static int slurp(const char *path, char *text)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return -1;
    size_t n = fread(text, 1, FILE_MAX, f);
    int err = ferror(f) ? EIO : (n >= FILE_MAX ? EFBIG : 0);
    fclose(f);
    if (err != 0) {
        errno = err;
        return -1;
    }
    text[n] = '\0';
    return 0;
}

bool ui_theme_is_yours(const char *name)
{
    return ui_theme_name_ok(name) && exists(sd_dir, name);
}

int ui_theme_load(const char *name, ui_text_theme *t)
{
    if (t == NULL || !ui_theme_name_ok(name))
        return ui__fail("ui_theme_load", EINVAL, "bad theme name \"%s\"", name != NULL ? name : "(null)");
    const char *dirs[2] = { sd_dir, sys_dir };
    for (int i = 0; i < 2; i++) {
        char path[160];
        static char text[FILE_MAX + 1];
        if (!path_of(path, sizeof path, dirs[i], name) || slurp(path, text) < 0) {
            if (errno == ENOENT || errno == ENODEV || errno == ENOTDIR || errno == ENAMETOOLONG)
                continue;
            return ui__fail("ui_theme_load", errno, "%s: %s", path, strerror(errno));
        }
        defaults(t);
        ui_theme_parse(text, t);
        snprintf(t->name, sizeof t->name, "%s", name);
        return 0;
    }
    return ui__fail("ui_theme_load", ENOENT, "no theme named \"%s\"", name);
}

// mkdir -p.
static int make_dirs(const char *path)
{
    char p[160];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; ; s++) {
        if (*s == '/' || *s == '\0') {
            char c = *s;
            *s = '\0';
            if (mkdir(p, 0777) < 0 && errno != EEXIST)
                return -1;
            *s = c;
            if (c == '\0')
                return 0;
        }
    }
}

int ui_theme_save(const ui_text_theme *t)
{
    if (t == NULL || !ui_theme_name_ok(t->name))
        return ui__fail("ui_theme_save", EINVAL, "bad theme name \"%s\"", t != NULL ? t->name : "(null)");
    char text[600], path[160];
    if (ui_theme_format(t, text, sizeof text) < 0 || !path_of(path, sizeof path, sd_dir, t->name))
        return -1;
    if (make_dirs(sd_dir) < 0)
        return ui__fail("ui_theme_save", errno, "%s: %s", sd_dir, strerror(errno));
    FILE *f = fopen(path, "wb");
    if (f == NULL)
        return ui__fail("ui_theme_save", errno, "%s: %s", path, strerror(errno));
    size_t len = strlen(text);
    bool ok = fwrite(text, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        int err = errno != 0 ? errno : EIO;
        unlink(path);
        return ui__fail("ui_theme_save", err, "%s: write failed: %s", path, strerror(err));
    }
    return 0;
}

int ui_theme_delete(const char *name)
{
    if (!ui_theme_name_ok(name))
        return ui__fail("ui_theme_delete", EINVAL, "bad theme name \"%s\"", name != NULL ? name : "(null)");
    if (!exists(sd_dir, name))
        return ui__fail("ui_theme_delete", exists(sys_dir, name) ? EPERM : ENOENT,
                        exists(sys_dir, name) ? "\"%s\" is a built-in theme" : "no theme named \"%s\"",
                        name);
    char path[160];
    path_of(path, sizeof path, sd_dir, name);
    if (unlink(path) < 0)
        return ui__fail("ui_theme_delete", errno, "%s: %s", path, strerror(errno));
    return 0;
}

// ---- A program's theme -----------------------------------------------------------

static bool config_name_ok(const char *s)
{
    size_t n = s != NULL ? strlen(s) : 0;
    if (n == 0 || n > ACE_CONFIG_NAME_MAX)
        return false;
    for (; *s != '\0'; s++)
        if (!isalnum((unsigned char)*s) && *s != '_' && *s != '-')
            return false;
    return true;
}

int ui_theme_for(const char *prog, const char *dflt, ui_text_theme *t)
{
    if (t == NULL || !config_name_ok(prog) || !ui_theme_name_ok(dflt))
        return ui__fail("ui_theme_for", EINVAL, "bad program \"%s\" or default theme \"%s\"",
                        prog != NULL ? prog : "(null)", dflt != NULL ? dflt : "(null)");
    char name[ACE_CONFIG_VALUE_MAX + 1];
    if (ace_config_get(prog, "text_theme", dflt, name, sizeof name) < 0)
        snprintf(name, sizeof name, "%s", dflt);
    if (ui_theme_load(name, t) == 0)
        return 0;
    if (strcmp(name, dflt) != 0 && ui_theme_load(dflt, t) == 0) {
        ui__fail("ui_theme_for", ENOENT, "%s.text_theme \"%s\" unusable: using \"%s\"", prog, name, dflt);
        return 0;
    }
    if (strcmp(dflt, "light") != 0 && ui_theme_load("light", t) == 0) {
        ui__fail("ui_theme_for", ENOENT, "%s: no theme \"%s\" or \"%s\": using \"light\"", prog, name, dflt);
        return 0;
    }
    defaults(t);
    ui__fail("ui_theme_for", ENOENT, "%s: no theme files: using the compiled-in \"light\"", prog);
    return 0;
}

int ui_theme_set_for(const char *prog, const char *name)
{
    if (!config_name_ok(prog) || !ui_theme_name_ok(name))
        return ui__fail("ui_theme_set_for", EINVAL, "bad program \"%s\" or theme \"%s\"",
                        prog != NULL ? prog : "(null)", name != NULL ? name : "(null)");
    if (ace_config_set(prog, "text_theme", name) < 0)
        return ui__fail("ui_theme_set_for", errno, "%s.text_theme = %s: %s", prog, name, strerror(errno));
    return 0;
}
