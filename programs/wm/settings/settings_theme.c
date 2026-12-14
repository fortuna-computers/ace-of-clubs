#include "settings_theme.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

const st_key st_keys[ST_NKEYS] = {
    { "wm", "bar", "Menu bar", ST_COLOR },
    { "wm", "bar_text", "Menu bar text", ST_COLOR },
    { "wm", "menu", "Menus", ST_COLOR },
    { "wm", "menu_text", "Menu text", ST_COLOR },
    { "wm", "menu_disabled", "Disabled text", ST_COLOR },
    { "wm", "highlight", "Selection", ST_COLOR },
    { "wm", "highlight_text", "Selection text", ST_COLOR },
    { "wm", "edge", "Outlines", ST_COLOR },
    { "wm", "bevel", "Light bevel", ST_COLOR_NONE },
    { "wm", "shadow", "Shadows", ST_COLOR_NONE },
    { "wm", "title", "Title bar", ST_COLOR },
    { "wm", "title_text", "Title bar text", ST_COLOR },
    { "wm", "title_focused", "Active title bar", ST_COLOR },
    { "wm", "title_focused_text", "Active title text", ST_COLOR },
    { "ui", "face", "Window face", ST_COLOR },
    { "ui", "text", "Window text", ST_COLOR },
    { "ui", "bevel_dark", "Dark bevel", ST_COLOR },
    { "ui", "field", "Field", ST_COLOR },
    { "ui", "field_text", "Field text", ST_COLOR },
    { "ui", "focus", "Focus rectangle", ST_COLOR },
    { "wm", "monitor", "System monitor", ST_COLOR },
    { "wm", "monitor_back", "System monitor background", ST_COLOR_NONE },
    { "wm", "font", "Font", ST_FONT },
};

static bool number_in(const char *s, int max)
{
    if (!isdigit((unsigned char)s[0]) || (s[0] == '0' && s[1] != '\0'))
        return false;
    int v = 0;
    for (; *s != '\0'; s++) {
        if (!isdigit((unsigned char)*s))
            return false;
        v = v * 10 + (*s - '0');
        if (v > max)
            return false;
    }
    return true;
}

bool st_valid(st_kind kind, const char *value)
{
    switch (kind) {
    case ST_COLOR:
        return number_in(value, 15);
    case ST_COLOR_NONE:
        return strcmp(value, "none") == 0 || number_in(value, 15);
    case ST_FONT:
        return number_in(value, 4);
    }
    return false;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
        *--end = '\0';
    return s;
}

static int find_key(const char *section, const char *key)
{
    for (int i = 0; i < ST_NKEYS; i++)
        if (strcmp(st_keys[i].section, section) == 0 && strcmp(st_keys[i].key, key) == 0)
            return i;
    return -1;
}

void st_parse(const char *text, st_theme *t)
{
    memset(t, 0, sizeof *t);
    char section[16] = "";
    while (*text != '\0') {
        char line[160];
        size_t n = strcspn(text, "\n");
        snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line - 1 ? n : sizeof line - 1), text);
        text += n + (text[n] == '\n');
        char *p = trim(line);
        if (*p == '\0' || *p == '#' || *p == ';')
            continue;
        if (*p == '[') {
            char *close = strchr(p, ']');
            if (close == NULL) {
                section[0] = '\0';
                continue;
            }
            *close = '\0';
            snprintf(section, sizeof section, "%s", trim(p + 1));
            continue;
        }
        char *eq = strchr(p, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        char *key = trim(p), *value = trim(eq + 1);
        if (strcmp(section, "wm") != 0 && strcmp(section, "ui") != 0)
            continue;
        int i = find_key(section, key);
        if (i < 0) {
            t->ignored++;   // another page's key (desktop..., clock_format) or unknown
            continue;
        }
        if (!st_valid(st_keys[i].kind, value)) {
            t->bad++;
            continue;
        }
        t->has[i] = true;
        snprintf(t->val[i], sizeof t->val[i], "%s", value);
    }
}

bool st_matches(const st_theme *t, const char *const vals[ST_NKEYS])
{
    bool any = false;
    for (int i = 0; i < ST_NKEYS; i++) {
        if (!t->has[i])
            continue;
        any = true;
        if (vals[i] == NULL || strcmp(vals[i], t->val[i]) != 0)
            return false;
    }
    return any;
}

bool st_name(const char *file, char *out, size_t size)
{
    size_t len = strlen(file);
    if (len <= 5 || strcmp(file + len - 5, ".conf") != 0 || len - 5 >= size)
        return false;
    memcpy(out, file, len - 5);
    out[len - 5] = '\0';
    out[0] = (char)toupper((unsigned char)out[0]);
    return true;
}

bool st_list_add(st_list *l, const char *dir, const char *file)
{
    st_entry e;
    if (!st_name(file, e.name, sizeof e.name) || e.name[0] == '\0')
        return false;
    if (snprintf(e.path, sizeof e.path, "%s/%s", dir, file) >= (int)sizeof e.path)
        return false;
    for (int i = 0; i < l->n; i++) {
        if (strcmp(l->e[i].name, e.name) == 0) {
            l->e[i] = e;
            return true;
        }
    }
    if (l->n >= ST_THEMES_MAX)
        return false;
    l->e[l->n++] = e;
    return true;
}

void st_list_sort(st_list *l)
{
    for (int i = 1; i < l->n; i++) {
        st_entry e = l->e[i];
        int j = i;
        for (; j > 0 && strcmp(l->e[j - 1].name, e.name) > 0; j--)
            l->e[j] = l->e[j - 1];
        l->e[j] = e;
    }
}
