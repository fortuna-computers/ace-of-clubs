// ide_conf.c -- the IDE's settings: defaults, parse and validate each key, write the changes.
#include "ide_conf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LUA_DEFAULT "/sys/sh/lua"

const char *const ide_conf_class_name[IDE_CONF_CLASSES] = {
    "normal", "keyword", "builtin", "string", "number", "comment", "operator", "heading",
    "emphasis", "code", "link", "type",
};

// The editor's built-in colors (sdk/ui/code/code_syntax.c); normal and operator use the
// field's text color, black.
static const int default_color[IDE_CONF_CLASSES] = { 0, 3, 11, 8, 9, 2, 0, 3, 10, 8, 3, 10 };

int ide_conf_default_color(int cls)
{
    return cls >= 0 && cls < IDE_CONF_CLASSES ? default_color[cls] : 0;
}

void ide_conf_defaults(ide_conf *c)
{
    memset(c, 0, sizeof *c);
    snprintf(c->font, sizeof c->font, "0");
    c->tab_width = 4;
    c->tab_spaces = c->auto_indent = c->line_numbers = c->brackets = c->folding = true;
    for (int i = 0; i < IDE_CONF_CLASSES; i++)
        c->color[i] = -1;
    c->toolbar = c->statusbar = true;
    c->output_height = 120;
    c->tree_width = 160;
    c->width = 640;
    c->height = 400;
    c->save_before_run = c->clear_output = true;
    snprintf(c->lua, sizeof c->lua, "%s", LUA_DEFAULT);
}

static const char *const md_name[] = { "ask", "editor", "viewer" };

static void bad(const char *key, const char *val, const char *want)
{
    fprintf(stderr, "ide: [ide] %s = %s: want %s, using the default\n", key, val, want);
}

static bool find(const ide_recent_ops *ops, const char *key, char *buf, size_t n)
{
    return ops->get(key, buf, n, ops->user) == 0;
}

static void get_bool(const ide_recent_ops *ops, const char *key, bool *dst)
{
    char v[IDE_PATH_MAX];
    if (!find(ops, key, v, sizeof v))
        return;
    if (!strcmp(v, "yes") || !strcmp(v, "1") || !strcmp(v, "on") || !strcmp(v, "true"))
        *dst = true;
    else if (!strcmp(v, "no") || !strcmp(v, "0") || !strcmp(v, "off") || !strcmp(v, "false"))
        *dst = false;
    else
        bad(key, v, "yes or no");
}

static void get_int(const ide_recent_ops *ops, const char *key, int *dst, int min, int max)
{
    char v[IDE_PATH_MAX], *end;
    if (!find(ops, key, v, sizeof v))
        return;
    long n = strtol(v, &end, 10);
    if (v[0] == '\0' || *end != '\0' || n < min || n > max) {
        char want[40];
        snprintf(want, sizeof want, "%d to %d", min, max);
        bad(key, v, want);
        return;
    }
    *dst = (int)n;
}

void ide_conf_load(ide_conf *c, const ide_recent_ops *ops)
{
    ide_conf_defaults(c);
    char v[IDE_PATH_MAX], key[32];
    if (find(ops, "font", v, sizeof v)) {
        // "0".."4", or an absolute path (the file is checked when it loads)
        if ((v[0] >= '0' && v[0] <= '4' && v[1] == '\0') || (v[0] == '/' && v[1] != '\0'))
            snprintf(c->font, sizeof c->font, "%s", v);
        else
            bad("font", v, "0 to 4 or the path of a font file");
    }
    get_int(ops, "tab_width", &c->tab_width, 1, 16);
    get_bool(ops, "tab_spaces", &c->tab_spaces);
    get_bool(ops, "vi", &c->vi);
    get_bool(ops, "auto_indent", &c->auto_indent);
    get_bool(ops, "line_numbers", &c->line_numbers);
    get_bool(ops, "brackets", &c->brackets);
    get_bool(ops, "folding", &c->folding);
    for (int i = 0; i < IDE_CONF_CLASSES; i++) {
        snprintf(key, sizeof key, "color_%s", ide_conf_class_name[i]);
        get_int(ops, key, &c->color[i], 0, 15);
    }
    char side[16] = "";
    if (find(ops, "tree_side", side, sizeof side)) {
        if (!strcmp(side, "right"))
            c->tree_right = true;
        else if (strcmp(side, "left"))
            bad("tree_side", side, "left or right");
    }
    get_bool(ops, "toolbar", &c->toolbar);
    get_bool(ops, "statusbar", &c->statusbar);
    get_int(ops, "output_height", &c->output_height, 48, 1024);
    get_int(ops, "tree_width", &c->tree_width, 80, 1024);
    get_int(ops, "width", &c->width, 320, 2048);
    get_int(ops, "height", &c->height, 200, 2048);
    get_bool(ops, "save_before_run", &c->save_before_run);
    get_bool(ops, "clear_output", &c->clear_output);
    if (find(ops, "lua", v, sizeof v)) {
        if (v[0] == '\0')
            bad("lua", v, "a path");
        else
            snprintf(c->lua, sizeof c->lua, "%s", v);
    }
    if (find(ops, "md_open", v, sizeof v)) {
        int i;
        for (i = 0; i < 3 && strcmp(v, md_name[i]); i++)
            ;
        if (i < 3)
            c->md_open = (ide_md_open)i;
        else
            bad("md_open", v, "ask, editor or viewer");
    }
    get_bool(ops, "reopen", &c->reopen);
}

typedef struct {
    const ide_recent_ops *ops;
    const char **failed;
    int rc;
} saver;

static void put(saver *s, const char *key, const char *value)
{
    if (s->rc == 0 && s->ops->set(key, value, s->ops->user) != 0) {
        s->rc = -1;
        *s->failed = key;
    }
}

static void put_int(saver *s, const char *key, int a, int b)
{
    char v[16];
    if (a != b) {
        snprintf(v, sizeof v, "%d", a);
        put(s, key, v);
    }
}

static void put_bool(saver *s, const char *key, bool a, bool b)
{
    if (a != b)
        put(s, key, a ? "yes" : "no");
}

int ide_conf_save(const ide_conf *n, const ide_conf *o, const ide_recent_ops *ops, const char **failed)
{
    const char *dummy;
    saver s = { ops, failed != NULL ? failed : &dummy, 0 };
    if (strcmp(n->font, o->font) != 0)
        put(&s, "font", n->font);
    put_int(&s, "tab_width", n->tab_width, o->tab_width);
    put_bool(&s, "tab_spaces", n->tab_spaces, o->tab_spaces);
    put_bool(&s, "vi", n->vi, o->vi);
    put_bool(&s, "auto_indent", n->auto_indent, o->auto_indent);
    put_bool(&s, "line_numbers", n->line_numbers, o->line_numbers);
    put_bool(&s, "brackets", n->brackets, o->brackets);
    put_bool(&s, "folding", n->folding, o->folding);
    for (int i = 0; i < IDE_CONF_CLASSES; i++) {
        if (n->color[i] == o->color[i])
            continue;
        char key[32];
        snprintf(key, sizeof key, "color_%s", ide_conf_class_name[i]);
        if (n->color[i] < 0)
            put(&s, key, NULL);
        else
            put_int(&s, key, n->color[i], o->color[i]);
    }
    if (n->tree_right != o->tree_right)
        put(&s, "tree_side", n->tree_right ? "right" : "left");
    put_bool(&s, "toolbar", n->toolbar, o->toolbar);
    put_bool(&s, "statusbar", n->statusbar, o->statusbar);
    put_int(&s, "output_height", n->output_height, o->output_height);
    put_int(&s, "tree_width", n->tree_width, o->tree_width);
    put_int(&s, "width", n->width, o->width);
    put_int(&s, "height", n->height, o->height);
    put_bool(&s, "save_before_run", n->save_before_run, o->save_before_run);
    put_bool(&s, "clear_output", n->clear_output, o->clear_output);
    if (strcmp(n->lua, o->lua) != 0)
        put(&s, "lua", n->lua);
    if (n->md_open != o->md_open)
        put(&s, "md_open", md_name[n->md_open]);
    put_bool(&s, "reopen", n->reopen, o->reopen);
    return s.rc;
}
