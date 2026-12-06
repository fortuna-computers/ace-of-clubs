// The config file format on text in memory: see config.h for the rules.
#include "config_parse.h"

#include <stdlib.h>
#include <string.h>

typedef enum { LINE_BLANK, LINE_SECTION, LINE_ENTRY, LINE_BAD } line_kind_t;

// One line, classified. name is the section's or the key's.
typedef struct {
    line_kind_t kind;
    char name[CONFIG_PARSE_NAME_MAX + 1];
    char value[CONFIG_PARSE_VALUE_MAX + 1];
    const char *why;   // LINE_BAD
} line_t;

static bool is_space(char c)
{
    return c == ' ' || c == '\t';
}

bool config_name_ok(const char *name)
{
    size_t len = strlen(name);
    if (len == 0 || len > CONFIG_PARSE_NAME_MAX)
        return false;
    for (const char *p = name; *p != '\0'; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')
              || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-'))
            return false;
    return true;
}

bool config_value_ok(const char *value)
{
    size_t len = strlen(value);
    if (len > CONFIG_PARSE_VALUE_MAX || strpbrk(value, "\r\n") != NULL)
        return false;
    return len == 0 || (!is_space(value[0]) && !is_space(value[len - 1]));
}

// Trim spaces at both ends of s[0..len), in place; returns the new start
// and sets *len.
static char *trim(char *s, size_t *len)
{
    while (*len > 0 && is_space(*s)) {
        s++;
        (*len)--;
    }
    while (*len > 0 && is_space(s[*len - 1]))
        (*len)--;
    s[*len] = '\0';
    return s;
}

static line_t bad(const char *why)
{
    return (line_t){ .kind = LINE_BAD, .why = why };
}

// start[0..len) is one line without its '\n'.
static line_t classify(const char *start, size_t len)
{
    if (len > 0 && start[len - 1] == '\r')
        len--;
    if (len > CONFIG_LINE_MAX)
        return bad("line too long");
    char buf[CONFIG_LINE_MAX + 1];
    memcpy(buf, start, len);
    buf[len] = '\0';
    char *s = trim(buf, &len);
    if (len == 0 || s[0] == '#' || s[0] == ';')
        return (line_t){ .kind = LINE_BLANK };

    line_t line = { 0 };
    if (s[0] == '[') {
        if (s[len - 1] != ']')
            return bad("section header without ']'");
        size_t name_len = len - 2;
        char *name = trim(s + 1, &name_len);
        if (!config_name_ok(name))
            return bad("bad section name");
        line.kind = LINE_SECTION;
        strcpy(line.name, name);
        return line;
    }

    char *eq = strchr(s, '=');
    if (eq == NULL)
        return bad("no '=' (key = value)");
    size_t key_len = (size_t)(eq - s);
    char *key = trim(s, &key_len);
    if (!config_name_ok(key))
        return bad("bad key name");
    size_t value_len = len - (size_t)(eq + 1 - s);
    char *value = trim(eq + 1, &value_len);
    if (value_len > CONFIG_PARSE_VALUE_MAX)
        return bad("value too long");
    line.kind = LINE_ENTRY;
    strcpy(line.name, key);
    strcpy(line.value, value);
    return line;
}

// The line at *pos: its start and length without the '\n'. Moves *pos past
// it. False at the end of the text.
static bool next_line(const char *text, size_t len, size_t *pos,
                      const char **start, size_t *line_len)
{
    if (*pos >= len)
        return false;
    *start = text + *pos;
    const char *nl = memchr(*start, '\n', len - *pos);
    *line_len = nl != NULL ? (size_t)(nl - *start) : len - *pos;
    *pos += *line_len + (nl != NULL ? 1 : 0);
    return true;
}

void config_parse(const char *text, size_t len, config_entry_fn *entry,
                  config_bad_fn *bad_line, void *ctx)
{
    char section[CONFIG_PARSE_NAME_MAX + 1] = "";
    size_t pos = 0;
    const char *start;
    size_t line_len;
    for (int number = 1; next_line(text, len, &pos, &start, &line_len); number++) {
        line_t line = classify(start, line_len);
        switch (line.kind) {
        case LINE_BLANK:
            break;
        case LINE_SECTION:
            strcpy(section, line.name);
            break;
        case LINE_ENTRY:
            if (section[0] == '\0')
                bad_line(ctx, number, "setting before any [section]");
            else
                entry(ctx, section, line.name, line.value);
            break;
        case LINE_BAD:
            bad_line(ctx, number, line.why);
            break;
        }
    }
}

const config_item_t *config_list_find(const config_list_t *list,
                                      const char *section, const char *key)
{
    for (size_t i = 0; i < list->count; i++)
        if (strcmp(list->items[i].section, section) == 0
            && strcmp(list->items[i].key, key) == 0)
            return &list->items[i];
    return NULL;
}

bool config_list_put(config_list_t *list, const char *section, const char *key,
                     const char *value, bool from_sd)
{
    config_item_t *e = (config_item_t *)config_list_find(list, section, key);
    if (e == NULL) {
        if (list->count == list->cap) {
            size_t cap = list->cap == 0 ? 8 : list->cap * 2;
            config_item_t *items = realloc(list->items, cap * sizeof *items);
            if (items == NULL)
                return false;
            list->items = items;
            list->cap = cap;
        }
        e = &list->items[list->count++];
        strcpy(e->section, section);
        strcpy(e->key, key);
    }
    strcpy(e->value, value);
    e->from_sd = from_sd;
    return true;
}

void config_list_free(config_list_t *list)
{
    free(list->items);
    *list = (config_list_t){ 0 };
}

size_t config_edit_size(size_t len, const char *section, const char *key,
                        const char *value)
{
    size_t size = len + 1;   // a missing last '\n'
    if (value != NULL)       // "\n[section]\nkey = value\n"
        size += strlen(section) + strlen(key) + strlen(value) + 9;
    return size;
}

// Where section.key's new line goes: the end of the last setting of the
// section's last header (or of that header). *has_key: the key is set in
// the section already. *found: the section exists. Positions are offsets
// past a line's '\n' (or the end of the text).
static size_t insert_point(const char *text, size_t len, const char *section,
                           const char *key, bool *found, bool *has_key)
{
    size_t at = 0;
    bool inside = false;
    *found = *has_key = false;
    size_t pos = 0;
    const char *start;
    size_t line_len;
    while (next_line(text, len, &pos, &start, &line_len)) {
        line_t line = classify(start, line_len);
        if (line.kind == LINE_SECTION) {
            inside = strcmp(line.name, section) == 0;
            if (inside) {
                *found = true;
                at = pos;
            }
        } else if (line.kind == LINE_ENTRY && inside) {
            at = pos;
            if (strcmp(line.name, key) == 0)
                *has_key = true;
        }
    }
    return at;
}

static size_t put(char *out, size_t n, const char *s)
{
    size_t len = strlen(s);
    memcpy(out + n, s, len);
    return n + len;
}

static size_t put_setting(char *out, size_t n, const char *key, const char *value)
{
    n = put(out, n, key);
    n = put(out, n, " = ");
    n = put(out, n, value);
    return put(out, n, "\n");
}

size_t config_edit(const char *text, size_t len, const char *section,
                   const char *key, const char *value, char *out)
{
    bool found, has_key;
    size_t at = insert_point(text, len, section, key, &found, &has_key);
    bool insert = value != NULL && found && !has_key;
    bool written = false;   // the key's line, when it is replaced
    bool inside = false;
    size_t n = 0;
    size_t pos = 0;
    const char *start;
    size_t line_len;
    while (next_line(text, len, &pos, &start, &line_len)) {
        line_t line = classify(start, line_len);
        if (line.kind == LINE_SECTION)
            inside = strcmp(line.name, section) == 0;
        if (line.kind == LINE_ENTRY && inside && strcmp(line.name, key) == 0) {
            if (value != NULL && !written) {
                n = put_setting(out, n, key, value);
                written = true;
            }
        } else {
            memcpy(out + n, start, line_len);
            n += line_len;
            out[n++] = '\n';
        }
        if (insert && pos == at)
            n = put_setting(out, n, key, value);
    }
    if (value != NULL && !found) {
        if (n > 0)
            out[n++] = '\n';
        n = put(out, n, "[");
        n = put(out, n, section);
        n = put(out, n, "]\n");
        n = put_setting(out, n, key, value);
    }
    return n;
}
