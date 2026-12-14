// ide_project.c -- parse and write the .project file. See ide_project.h.
#include "ide_project.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ide_project_init(ide_project *p)
{
    memset(p, 0, sizeof *p);
    strcpy(p->main, "main.lua");
    p->active = -1;
}

static void free_list(char **v, int n)
{
    for (int i = 0; i < n; i++)
        free(v[i]);
    free(v);
}

void ide_project_free(ide_project *p)
{
    free_list(p->tabs, p->ntabs);
    free_list(p->expanded, p->nexpanded);
    free_list(p->extra, p->nextra);
    ide_project_init(p);
}

static int list_add(char ***v, int *n, const char *s, size_t len)
{
    char **nv = realloc(*v, (size_t)(*n + 1) * sizeof *nv);
    if (!nv) return -1;
    *v = nv;
    char *copy = malloc(len + 1);
    if (!copy) return -1;
    memcpy(copy, s, len);
    copy[len] = 0;
    (*v)[(*n)++] = copy;
    return 0;
}

int ide_project_path_ok(const char *rel)
{
    if (!rel || !*rel || rel[0] == '/' || strlen(rel) >= IDE_PATH_MAX)
        return 0;
    for (const char *c = rel; *c; ) {
        const char *e = strchr(c, '/');
        size_t n = e ? (size_t)(e - c) : strlen(c);
        if (n == 2 && c[0] == '.' && c[1] == '.')
            return 0;
        c += n;
        if (*c == '/') c++;
    }
    return 1;
}

int ide_project_add_tab(ide_project *p, const char *rel)
{
    if (!ide_project_path_ok(rel)) { errno = EINVAL; return -1; }
    return list_add(&p->tabs, &p->ntabs, rel, strlen(rel));
}

int ide_project_add_expanded(ide_project *p, const char *rel)
{
    if (!ide_project_path_ok(rel)) { errno = EINVAL; return -1; }
    return list_add(&p->expanded, &p->nexpanded, rel, strlen(rel));
}

static int is_blank(char c) { return c == ' ' || c == '\t'; }

// One line (CR already removed). Returns 0 or -1 ENOMEM.
static int parse_line(ide_project *p, const char *ln, size_t len, const char *where, int lineno)
{
    const char *s = ln, *e = ln + len;
    while (s < e && is_blank(*s)) s++;
    while (e > s && is_blank(e[-1])) e--;
    if (s == e || *s == '#')
        return list_add(&p->extra, &p->nextra, ln, len);
    const char *eq = memchr(s, '=', (size_t)(e - s));
    if (!eq) {
        fprintf(stderr, "%s:%d: not a 'key = value' line, kept\n", where, lineno);
        return list_add(&p->extra, &p->nextra, ln, len);
    }
    const char *k = eq, *v = eq + 1;
    while (k > s && is_blank(k[-1])) k--;
    while (v < e && is_blank(*v)) v++;
    size_t klen = (size_t)(k - s), vlen = (size_t)(e - v);
#define KEY(name) (klen == sizeof name - 1 && !memcmp(s, name, klen))
    char val[IDE_PATH_MAX];
    int is_path = KEY("main") || KEY("tab") || KEY("expanded");
    if (KEY("main") || KEY("args") || KEY("tab") || KEY("expanded") || KEY("active")) {
        if (vlen >= sizeof val) {
            fprintf(stderr, "%s:%d: value too long, dropped\n", where, lineno);
            return 0;
        }
        memcpy(val, v, vlen);
        val[vlen] = 0;
        if (is_path && !ide_project_path_ok(val)) {
            fprintf(stderr, "%s:%d: bad path '%s', dropped\n", where, lineno, val);
            return 0;
        }
    }
    if (KEY("main")) strcpy(p->main, val);
    else if (KEY("args")) strcpy(p->args, val);
    else if (KEY("tab")) return list_add(&p->tabs, &p->ntabs, val, vlen);
    else if (KEY("expanded")) return list_add(&p->expanded, &p->nexpanded, val, vlen);
    else if (KEY("active")) {
        char *end;
        long n = strtol(val, &end, 10);
        if (end == val || *end) {
            fprintf(stderr, "%s:%d: bad active '%s', ignored\n", where, lineno, val);
            p->active = -1;
        } else
            p->active = n < 0 || n > 1000000 ? 1000000 : (int)n;  // range-checked at the end
    } else
        return list_add(&p->extra, &p->nextra, ln, len);   // unknown key: kept
#undef KEY
    return 0;
}

int ide_project_parse(ide_project *p, const char *text, size_t len, const char *where)
{
    int lineno = 0;
    size_t i = 0;
    while (i < len) {
        const char *nl = memchr(text + i, '\n', len - i);
        size_t end = nl ? (size_t)(nl - text) : len;
        size_t n = end - i;
        if (n && text[i + n - 1] == '\r') n--;
        lineno++;
        if (parse_line(p, text + i, n, where, lineno) < 0) { errno = ENOMEM; return -1; }
        i = end + 1;
    }
    if (p->active >= p->ntabs) {
        if (p->active != -1)
            fprintf(stderr, "%s: active %d out of range, ignored\n", where, p->active);
        p->active = -1;
    }
    return 0;
}

char *ide_project_format(const ide_project *p)
{
    size_t cap = 64 + 2 * IDE_PATH_MAX;
    for (int i = 0; i < p->ntabs; i++) cap += strlen(p->tabs[i]) + 8;
    for (int i = 0; i < p->nexpanded; i++) cap += strlen(p->expanded[i]) + 16;
    for (int i = 0; i < p->nextra; i++) cap += strlen(p->extra[i]) + 2;
    char *out = malloc(cap), *w = out;
    if (!out) { errno = ENOMEM; return NULL; }
    w += sprintf(w, "main = %s\nargs = %s\n", p->main, p->args);
    for (int i = 0; i < p->ntabs; i++) w += sprintf(w, "tab = %s\n", p->tabs[i]);
    if (p->active >= 0) w += sprintf(w, "active = %d\n", p->active);
    for (int i = 0; i < p->nexpanded; i++) w += sprintf(w, "expanded = %s\n", p->expanded[i]);
    for (int i = 0; i < p->nextra; i++) w += sprintf(w, "%s\n", p->extra[i]);
    return out;
}
