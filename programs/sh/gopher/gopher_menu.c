// gopher: parsing answers into lines, item types, display helpers.
#include "gopher_menu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// --- the item types, as data

static const struct {
    char type;
    const char *label;
    gopher_action_t action;
} types[] = {
    { '1', "[DIR]", GOPHER_ACT_MENU },
    { '0', "[TXT]", GOPHER_ACT_TEXT },
    { '7', "[ ? ]", GOPHER_ACT_SEARCH },
    { 'h', "[WWW]", GOPHER_ACT_WWW },
    { '3', "[ERR]", GOPHER_ACT_NONE },
    { 'i', "      ", GOPHER_ACT_NONE },
    { '9', "[BIN]", GOPHER_ACT_BINARY },
    { '5', "[BIN]", GOPHER_ACT_BINARY },
    { 'd', "[BIN]", GOPHER_ACT_BINARY },
    { 'g', "[IMG]", GOPHER_ACT_BINARY },
    { 'I', "[IMG]", GOPHER_ACT_BINARY },
    { 's', "[SND]", GOPHER_ACT_BINARY },
    { '8', "[TEL]", GOPHER_ACT_TELNET },
    { 'T', "[TEL]", GOPHER_ACT_TELNET },
    { '2', "[CSO]", GOPHER_ACT_CSO },
};

static int type_index(char type)
{
    for (size_t i = 0; i < sizeof types / sizeof *types; i++)
        if (types[i].type == type)
            return (int)i;
    return -1;
}

gopher_action_t gopher_type_action(char type)
{
    int i = type_index(type);
    return i < 0 ? GOPHER_ACT_UNKNOWN : types[i].action;
}

void gopher_type_label(char type, char *out)
{
    int i = type_index(type);
    if (i >= 0)
        strcpy(out, types[i].label);
    else
        // The byte comes from the server: a control byte must not reach the terminal.
        snprintf(out, 8, "[ %c ]", (type >= 0x20 && type < 0x7f) ? type : '?');
}

// --- a growing buffer for the parsed strings

typedef struct {
    char *p;
    size_t len, cap;
    int failed;
} sbuf_t;

static void sb_put(sbuf_t *b, char c)
{
    if (b->failed)
        return;
    if (b->len == b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        char *p = realloc(b->p, cap);
        if (p == NULL) {
            b->failed = 1;
            return;
        }
        b->p = p;
        b->cap = cap;
    }
    b->p[b->len++] = c;
}

// Append s[0..n) cleaned for the screen: no control bytes (the terminal would
// obey them) and, with expand, tabs turned into spaces up to a multiple of 8
// columns. *col counts the characters since the start of the line.
static void put_clean(sbuf_t *b, const char *s, size_t n, int expand, size_t *col)
{
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\t' && expand) {
            do {
                sb_put(b, ' ');
                (*col)++;
            } while (*col % 8 != 0);
        } else if (c == '\t' && !expand) {
            sb_put(b, '\t');
        } else if (c >= 0x20 && c != 0x7f) {
            sb_put(b, (char)c);
            if ((c & 0xC0) != 0x80)
                (*col)++;
        }
    }
}

static int parse_port(const char *s)
{
    char *end;
    long v = strtol(s, &end, 10);
    return (end != s && *end == '\0' && v >= 1 && v <= 65535) ? (int)v : 70;
}

gopher_page_t *gopher_page_parse(gopher_parse_t how, const char *raw, size_t len, int truncated)
{
    gopher_page_t *p = calloc(1, sizeof *p);
    if (p == NULL)
        return NULL;
    sbuf_t b = { 0 };
    size_t cap = 0;
    p->truncated = truncated;
    sb_put(&b, '\0');   // offset 0 is the empty string
    for (size_t pos = 0; pos < len;) {
        const char *line = raw + pos;
        const char *nl = memchr(line, '\n', len - pos);
        size_t n = nl ? (size_t)(nl - line) : len - pos;
        pos += n + (nl ? 1 : 0);
        if (n > 0 && line[n - 1] == '\r')
            n--;
        if (n == 1 && line[0] == '.')
            break;
        if (n >= 2 && line[0] == '.' && line[1] == '.') {
            line++;
            n--;
        }
        if (p->n == (int)cap) {
            cap = cap ? cap * 2 : 64;
            gopher_line_t *l = realloc(p->lines, cap * sizeof *l);
            if (l == NULL) {
                b.failed = 1;
                break;
            }
            p->lines = l;
        }
        gopher_line_t *l = &p->lines[p->n++];
        *l = (gopher_line_t){ .type = 'i', .text = b.len, .selector = 0, .host = 0, .port = 70 };
        size_t col = 0;
        const char *tab = how == GOPHER_PARSE_MENU && n > 0 ? memchr(line + 1, '\t', n - 1) : NULL;
        if (tab == NULL) {   // text, or a menu line without fields: shown whole
            put_clean(&b, line, n, how == GOPHER_PARSE_TEXT, &col);
            sb_put(&b, '\0');
            continue;
        }
        // type, display TAB selector TAB host TAB port [TAB extra...]
        const char *field[4] = { line + 1, NULL, NULL, NULL };
        size_t flen[4] = { (size_t)(tab - line - 1), 0, 0, 0 };
        const char *end = line + n;
        for (int f = 1; f < 4; f++) {
            const char *start = field[f - 1] + flen[f - 1];
            if (start >= end)
                break;
            field[f] = start + 1;
            const char *t = memchr(field[f], '\t', (size_t)(end - field[f]));
            flen[f] = t ? (size_t)(t - field[f]) : (size_t)(end - field[f]);
        }
        l->type = line[0];
        put_clean(&b, field[0], flen[0], 0, &col);
        sb_put(&b, '\0');
        if (field[2] == NULL || flen[2] == 0) {      // no host: not an item
            if (l->type != 'i' && l->type != '3')
                l->type = 'i';
            continue;
        }
        l->selector = b.len;
        for (size_t i = 0; i < flen[1]; i++)
            if ((unsigned char)field[1][i] >= 0x20 || field[1][i] == '\t')
                sb_put(&b, field[1][i]);
        sb_put(&b, '\0');
        l->host = b.len;
        for (size_t i = 0; i < flen[2]; i++)
            if ((unsigned char)field[2][i] > 0x20)
                sb_put(&b, field[2][i]);
        sb_put(&b, '\0');
        if (field[3] != NULL) {
            char port[8];
            snprintf(port, sizeof port, "%.*s", (int)(flen[3] < 7 ? flen[3] : 7), field[3]);
            l->port = parse_port(port);
        }
    }
    if (b.failed) {
        free(b.p);
        gopher_page_free(p);
        return NULL;
    }
    p->buf = b.p;
    p->size = b.len;
    return p;
}

void gopher_page_free(gopher_page_t *p)
{
    if (p == NULL)
        return;
    free(p->lines);
    free(p->buf);
    free(p);
}

size_t gopher_page_bytes(const gopher_page_t *p)
{
    return sizeof *p + p->size + (size_t)p->n * sizeof *p->lines;
}

int gopher_selectable(const gopher_page_t *p, int i)
{
    const gopher_line_t *l = &p->lines[i];
    return l->host != 0 && gopher_type_action(l->type) != GOPHER_ACT_NONE;
}

void gopher_line_url(const gopher_page_t *p, int i, gopher_url_t *u)
{
    const gopher_line_t *l = &p->lines[i];
    memset(u, 0, sizeof *u);
    snprintf(u->host, sizeof u->host, "%s", p->buf + l->host);
    u->port = l->port;
    u->type = l->type;
    snprintf(u->selector, sizeof u->selector, "%s", p->buf + l->selector);
}

void gopher_menu_line(const gopher_page_t *p, int i, char *buf, size_t size)
{
    char label[8];
    gopher_type_label(p->lines[i].type, label);
    int n = snprintf(buf, size, "%s %s", label, gopher_text(p, i));
    if (gopher_selectable(p, i) && n >= 0 && (size_t)n + 1 < size) {
        gopher_url_t u;
        gopher_line_url(p, i, &u);
        buf[n++] = '\t';
        gopher_url_format(&u, buf + n, size - (size_t)n);
    }
}

// --- display helpers

static int is_cont(char c)
{
    return ((unsigned char)c & 0xC0) == 0x80;
}

size_t gopher_chars(const char *s)
{
    size_t n = 0;
    for (; *s != '\0'; s++)
        n += !is_cont(*s);
    return n;
}

size_t gopher_clip(const char *s, int cols)
{
    size_t i = 0;
    int seen = 0;
    for (; s[i] != '\0'; i++) {
        if (!is_cont(s[i])) {
            if (seen == cols)
                break;
            seen++;
        }
    }
    return i;
}

const char *gopher_tail(const char *s, int cols)
{
    size_t chars = gopher_chars(s);
    if (chars <= (size_t)cols)
        return s;
    size_t skip = chars - (size_t)cols;
    while (skip > 0 || is_cont(*s)) {
        if (!is_cont(*s))
            skip--;
        s++;
    }
    return s;
}

size_t gopher_wrap_next(const char *line, size_t off, int cols)
{
    return off + gopher_clip(line + off, cols < 1 ? 1 : cols);
}

int gopher_find(const char *text, const char *needle)
{
    size_t n = strlen(needle);
    for (; *text != '\0'; text++) {
        size_t i = 0;
        for (; i < n; i++) {
            char a = text[i], b = needle[i];
            if (a >= 'A' && a <= 'Z')
                a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z')
                b = (char)(b + 32);
            if (a != b)
                break;
        }
        if (i == n)
            return 1;
        if (text[i] == '\0')
            return 0;
    }
    return n == 0;
}
