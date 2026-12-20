// news_page.c: see news_page.h.
#include "news_page.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    char *p;
    size_t len, cap;
    int oom;
} sb;

static void put(sb *b, const char *s, size_t n)
{
    if (b->oom)
        return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 1024;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *q = realloc(b->p, cap);
        if (q == NULL) {
            b->oom = 1;
            return;
        }
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = '\0';
}

static void puts_(sb *b, const char *s)
{
    put(b, s, strlen(s));
}

// Text and attribute values: the four characters HTML cares about.
static void put_escaped(sb *b, const char *s)
{
    for (; *s != '\0'; s++) {
        switch (*s) {
        case '<': puts_(b, "&lt;"); break;
        case '>': puts_(b, "&gt;"); break;
        case '&': puts_(b, "&amp;"); break;
        case '"': puts_(b, "&quot;"); break;
        default: put(b, s, 1); break;
        }
    }
}

char *news_page_html(const news_article *a, size_t *len)
{
    if (a == NULL) {
        errno = EINVAL;
        return NULL;
    }
    sb b = { 0 };
    puts_(&b, "<h1>");
    put_escaped(&b, a->headline[0] != '\0' ? a->headline : "(no title)");
    puts_(&b, "</h1>");
    puts_(&b, a->standfirst);

    char when[32] = "";
    if (a->date != 0) {
        struct tm tm;
        if (localtime_r(&a->date, &tm) != NULL)
            strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tm);
    }
    if (when[0] != '\0' || a->byline[0] != '\0') {
        puts_(&b, "<p><i>");
        put_escaped(&b, a->byline);
        if (when[0] != '\0' && a->byline[0] != '\0')
            puts_(&b, ", ");
        put_escaped(&b, when);
        puts_(&b, "</i></p>");
    }
    puts_(&b, "<hr>");
    if (a->main != NULL)
        puts_(&b, a->main);   // the main picture comes before the text
    puts_(&b, a->body);
    if (a->url[0] != '\0') {
        puts_(&b, "<hr><p><a href=\"");
        put_escaped(&b, a->url);
        puts_(&b, "\">Read on theguardian.com</a></p>");
    }
    if (b.oom) {
        free(b.p);
        errno = ENOMEM;
        return NULL;
    }
    if (len != NULL)
        *len = b.len;
    return b.p;
}
