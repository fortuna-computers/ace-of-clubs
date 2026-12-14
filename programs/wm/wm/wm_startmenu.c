// The Start menu's items and command lines (wm_startmenu.h).
#include "wm_startmenu.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TITLE "Ace of Clubs"
#define SECTIONS_MAX 64

// One line of a file that counts: an entry or a separator.
typedef struct {
    int section;                   // -1: the top level
    bool separator;
    const char *label, *command;
} line_t;

typedef struct {
    wm_start_log_fn log;
    void *ctx;
    line_t *lines;
    int n, size;
    const char *section[SECTIONS_MAX];
    int sections;
} parser;

static void say(parser *p, const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (p->log != NULL)
        p->log(p->ctx, buf);
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
    return s;
}

static bool add(parser *p, line_t l)
{
    if (p->n == p->size) {
        int size = p->size > 0 ? p->size * 2 : 32;
        line_t *more = realloc(p->lines, (size_t)size * sizeof *more);
        if (more == NULL)
            return false;
        p->lines = more;
        p->size = size;
    }
    p->lines[p->n++] = l;
    return true;
}

// The section named name, made when new; -2 when there is no room (logged).
static int section(parser *p, const char *file, int line, const char *name)
{
    for (int i = 0; i < p->sections; i++) {
        if (strcmp(p->section[i], name) == 0)
            return i;
    }
    if (p->sections == SECTIONS_MAX) {
        say(p, "%s:%d: more than %d sections; [%s] left out", file, line, SECTIONS_MAX, name);
        return -2;
    }
    p->section[p->sections] = name;
    return p->sections++;
}

// One file's text (a copy, cut in place). false: out of memory.
static bool parse_file(parser *p, const char *file, char *text)
{
    int current = -1;              // -2: a section left out (its entries too)
    int number = 0;
    for (char *s = text, *next; s != NULL; s = next) {
        number++;
        next = strchr(s, '\n');
        if (next != NULL)
            *next++ = '\0';
        size_t len = strlen(s);
        if (len > 0 && s[len - 1] == '\r')
            s[len - 1] = '\0';
        char *l = trim(s);
        if (*l == '\0' || *l == '#' || *l == ';')
            continue;
        if (*l == '[' && l[strlen(l) - 1] == ']') {
            l[strlen(l) - 1] = '\0';
            char *name = trim(l + 1);
            if (*name == '\0') {
                say(p, "%s:%d: an empty section name; line skipped", file, number);
                current = -2;
            } else if (strlen(name) > WM_MENU_LABEL_MAX) {
                say(p, "%s:%d: a section name of %zu bytes, over %d; line skipped", file, number,
                    strlen(name), WM_MENU_LABEL_MAX);
                current = -2;
            } else {
                current = section(p, file, number, name);
            }
            continue;
        }
        if (current == -2)
            continue;
        if (strcmp(l, "-") == 0) {
            if (!add(p, (line_t){ .section = current, .separator = true }))
                return false;
            continue;
        }
        char *eq = strchr(l, '=');
        if (eq == NULL) {
            say(p, "%s:%d: no '=' (Label = command); line skipped", file, number);
            continue;
        }
        *eq = '\0';
        char *label = trim(l), *command = trim(eq + 1);
        if (*label == '\0')
            say(p, "%s:%d: an empty label; line skipped", file, number);
        else if (strlen(label) > WM_MENU_LABEL_MAX)
            say(p, "%s:%d: a label of %zu bytes, over %d; line skipped", file, number,
                strlen(label), WM_MENU_LABEL_MAX);
        else if (*command == '\0')
            say(p, "%s:%d: an empty command; line skipped", file, number);
        else if (strlen(command) > WM_START_COMMAND_MAX)
            say(p, "%s:%d: a command of %zu bytes, over %d; line skipped", file, number,
                strlen(command), WM_START_COMMAND_MAX);
        else if (!add(p, (line_t){ .section = current, .label = label, .command = command }))
            return false;
    }
    return true;
}

// ---- Building the items --------------------------------------------------

typedef struct {
    wm_start_menu *sm;
    int room;                      // the last index the entries may use, plus one
    bool full;                     // the entries ran out of room
} builder;

static void item(wm_start_menu *sm, uint8_t depth, uint8_t flags, uint16_t id, const char *label)
{
    sm->items[sm->n++] = (wm_menu_item){ .depth = depth, .flags = flags, .id = id,
                                         .label = label };
}

static bool entry(builder *b, uint8_t depth, const line_t *l)
{
    wm_start_menu *sm = b->sm;
    if (sm->n >= b->room) {
        b->full = true;
        return false;
    }
    if (l->separator) {
        item(sm, depth, WM_MENU_SEPARATOR, 0, "");
        return true;
    }
    sm->command[sm->programs] = l->command;
    item(sm, depth, 0, (uint16_t)(WM_START_PROGRAM + sm->programs++), l->label);
    return true;
}

static bool any_entry(const parser *p, int s)
{
    for (int i = 0; i < p->n; i++) {
        if (p->lines[i].section == s && !p->lines[i].separator)
            return true;
    }
    return false;
}

static void entries(builder *b, parser *p)
{
    wm_start_menu *sm = b->sm;
    for (int i = 0; i < p->n && !b->full; i++) {
        if (p->lines[i].section == -1)
            entry(b, 1, &p->lines[i]);
    }
    for (int s = 0; s < p->sections && !b->full; s++) {
        if (!any_entry(p, s)) {
            say(p, "start.menu: [%s] has no entries; left out", p->section[s]);
            continue;
        }
        int n = sm->n, programs = sm->programs;
        if (sm->n >= b->room) {
            b->full = true;
            break;
        }
        item(sm, 1, 0, 0, p->section[s]);
        bool shown = false;
        for (int i = 0; i < p->n && !b->full; i++) {
            if (p->lines[i].section == s && entry(b, 2, &p->lines[i]))
                shown |= !p->lines[i].separator;
        }
        if (!shown) {   // cut before its first entry: the submenu goes too
            sm->n = n;
            sm->programs = programs;
        }
    }
    if (b->full)
        say(p, "start.menu: more than %d menu items; the rest left out", WM_MENU_ITEMS_MAX);
}

int wm_start_build(wm_start_menu *sm, const wm_start_file *files, int n, bool quit_gui,
                   wm_start_log_fn log, void *ctx)
{
    sm->n = sm->programs = 0;
    sm->text = NULL;
    size_t total = 0;
    for (int i = 0; i < n; i++)
        total += (files[i].text != NULL ? files[i].len : 0) + 1;
    char *text = malloc(total > 0 ? total : 1);
    if (text == NULL)
        return -ENOMEM;
    parser p = { .log = log, .ctx = ctx };
    char *at = text;
    for (int i = 0; i < n; i++) {
        size_t len = files[i].text != NULL ? files[i].len : 0;
        memcpy(at, files[i].text != NULL ? files[i].text : "", len);
        at[len] = '\0';   // a NUL inside the text ends it there
        if (!parse_file(&p, files[i].name, at)) {
            free(p.lines);
            free(text);
            return -ENOMEM;
        }
        at += len + 1;
    }
    sm->text = text;

    int tail = quit_gui ? 5 : 4;   // a separator and the fixed items at the end
    item(sm, 0, 0, 0, TITLE);
    item(sm, 1, 0, WM_START_ABOUT, "About Ace of Clubs");
    item(sm, 1, WM_MENU_SEPARATOR, 0, "");
    int before = sm->n;
    builder b = { .sm = sm, .room = WM_MENU_ITEMS_MAX - tail };
    entries(&b, &p);
    free(p.lines);
    if (sm->n > before)
        item(sm, 1, WM_MENU_SEPARATOR, 0, "");
    item(sm, 1, 0, WM_START_KSHELL, "kshell");
    if (quit_gui)
        item(sm, 1, 0, WM_START_QUIT, "Quit GUI");
    item(sm, 1, 0, WM_START_RESTART, "Restart...");
    item(sm, 1, 0, WM_START_TURN_OFF, "Turn off...");
    return 0;
}

void wm_start_free(wm_start_menu *sm)
{
    free(sm->text);
    sm->text = NULL;
    sm->n = sm->programs = 0;
}

const char *wm_start_command(const wm_start_menu *sm, uint16_t id)
{
    if (id < WM_START_PROGRAM || id - WM_START_PROGRAM >= sm->programs)
        return NULL;
    return sm->command[id - WM_START_PROGRAM];
}

// ---- Command lines -------------------------------------------------------

int wm_start_split(char *line, char *argv[WM_START_ARGS_MAX + 1], char *why, size_t size)
{
    int argc = 0;
    for (char *s = line;;) {
        while (*s == ' ' || *s == '\t')
            *s++ = '\0';
        if (*s == '\0')
            break;
        if (argc == WM_START_ARGS_MAX) {
            snprintf(why, size, "more than %d words", WM_START_ARGS_MAX);
            return -E2BIG;
        }
        argv[argc++] = s;
        while (*s != '\0' && *s != ' ' && *s != '\t')
            s++;
    }
    argv[argc] = NULL;
    if (argc == 0) {
        snprintf(why, size, "an empty command");
        return -EINVAL;
    }
    if (argv[0][0] != '/') {
        snprintf(why, size, "not an absolute path: %s", argv[0]);
        return -EINVAL;
    }
    return argc;
}
