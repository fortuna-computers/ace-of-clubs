// wiki_sections.c: see wiki_sections.h.
#include "wiki_sections.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wiki_clean.h"

static char *dup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d != NULL)
        memcpy(d, s, n);
    return d;
}

void wiki_sections_free(wiki_sections *ws)
{
    if (ws == NULL)
        return;
    for (int i = 0; i < ws->nparts; i++) {
        free(ws->part[i].heading);
        free(ws->part[i].anchor);
        free(ws->part[i].html);
    }
    for (int i = 0; i < ws->noutline; i++) {
        free(ws->outline[i].text);
        free(ws->outline[i].anchor);
    }
    free(ws->part);
    free(ws->outline);
    free(ws);
}

wiki_sections *wiki_sections_new(const wiki_section *s, int n, const char *lang)
{
    wiki_sections *ws = calloc(1, sizeof *ws);
    if (ws == NULL)
        return NULL;
    ws->part = calloc((size_t)n + 1, sizeof *ws->part);
    ws->outline = calloc((size_t)n + 1, sizeof *ws->outline);
    if (ws->part == NULL || ws->outline == NULL) {
        wiki_sections_free(ws);
        return NULL;
    }
    ws->nparts = 1;   // the lead
    bool dropping = false;
    for (int i = 0; i < n; i++) {
        if (s[i].index <= 0 || s[i].level < 2)
            continue;   // from a template, or not a section
        if (s[i].level == 2)
            dropping = wiki_clean_drops_section(s[i].line, lang);
        if (dropping)
            continue;
        wiki_outline_entry *o = &ws->outline[ws->noutline];
        o->level = s[i].level;
        o->text = dup(s[i].line);
        o->anchor = dup(s[i].anchor);
        if (o->text == NULL || o->anchor == NULL) {
            free(o->text);
            free(o->anchor);
            wiki_sections_free(ws);
            return NULL;
        }
        if (s[i].level == 2) {
            wiki_part *p = &ws->part[ws->nparts++];
            p->heading = dup(s[i].line);
            p->anchor = dup(s[i].anchor);
            p->index = s[i].index;
            if (p->heading == NULL || p->anchor == NULL) {
                ws->noutline++;
                wiki_sections_free(ws);
                return NULL;
            }
        }
        o->part = ws->nparts - 1;
        ws->noutline++;
    }
    return ws;
}

int wiki_sections_set(wiki_sections *ws, int i, char *html, size_t len)
{
    if (i < 0 || i >= ws->nparts)
        return -1;
    free(ws->part[i].html);
    ws->part[i].html = html;
    ws->part[i].len = html != NULL ? len : 0;
    ws->part[i].failed = false;
    return 0;
}

bool wiki_sections_loaded(const wiki_sections *ws, int i)
{
    return i >= 0 && i < ws->nparts && ws->part[i].html != NULL;
}

int wiki_sections_missing(const wiki_sections *ws, int *first)
{
    int n = 0;
    if (first != NULL)
        *first = -1;
    for (int i = 0; i < ws->nparts; i++) {
        if (ws->part[i].html != NULL)
            continue;
        if (n++ == 0 && first != NULL)
            *first = i;
    }
    return n;
}

size_t wiki_sections_bytes(const wiki_sections *ws)
{
    size_t total = 0;
    for (int i = 0; i < ws->nparts; i++)
        total += ws->part[i].len;
    return total;
}

// A growing buffer.
typedef struct { char *p; size_t n, cap; bool bad; } buf;

static void put(buf *b, const char *s, size_t n)
{
    if (b->bad)
        return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap != 0 ? b->cap : 4096;
        while (cap < b->n + n + 1)
            cap *= 2;
        char *p = realloc(b->p, cap);
        if (p == NULL) {
            b->bad = true;
            return;
        }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}

static void puts_(buf *b, const char *s)
{
    put(b, s, strlen(s));
}

// Text in an HTML body or attribute value.
static void put_escaped(buf *b, const char *s)
{
    for (; *s != '\0'; s++) {
        switch (*s) {
        case '&': puts_(b, "&amp;"); break;
        case '<': puts_(b, "&lt;"); break;
        case '>': puts_(b, "&gt;"); break;
        case '"': puts_(b, "&quot;"); break;
        default: put(b, s, 1);
        }
    }
}

char *wiki_sections_html(const wiki_sections *ws, size_t *len)
{
    buf b = { 0 };
    puts_(&b, "");   // a page is never NULL, even with nothing in it
    for (int i = 0; i < ws->nparts; i++) {
        const wiki_part *p = &ws->part[i];
        if (p->html != NULL) {
            put(&b, p->html, p->len);
            puts_(&b, "\n");
            continue;
        }
        char num[16];
        snprintf(num, sizeof num, "%d", i);
        puts_(&b, "<h2 id=\"");
        put_escaped(&b, p->anchor != NULL ? p->anchor : "");
        puts_(&b, "\">");
        put_escaped(&b, p->heading != NULL ? p->heading : "");
        puts_(&b, "</h2>\n<p><a href=\"#wiki-load-");
        puts_(&b, num);
        puts_(&b, "\">Load section</a></p>\n");
    }
    if (b.bad) {
        free(b.p);
        return NULL;
    }
    if (len != NULL)
        *len = b.n;
    return b.p;
}

int wiki_sections_link(const char *href)
{
    static const char pre[] = "#wiki-load-";
    if (href == NULL || strncmp(href, pre, sizeof pre - 1) != 0)
        return -1;
    const char *d = href + sizeof pre - 1;
    if (*d == '\0')
        return -1;
    int n = 0;
    for (; *d != '\0'; d++) {
        if (*d < '0' || *d > '9' || n > 100000)
            return -1;
        n = n * 10 + (*d - '0');
    }
    return n;
}

int wiki_sections_part_of(const wiki_sections *ws, const char *anchor)
{
    for (int i = 0; i < ws->noutline; i++)
        if (strcmp(ws->outline[i].anchor, anchor) == 0)
            return ws->outline[i].part;
    return -1;
}
