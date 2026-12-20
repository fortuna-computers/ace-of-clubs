// rss_page.c: see rss_page.h.
#include "rss_page.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <time.h>

typedef struct {
    char *p;
    size_t len, cap;
    bool oom;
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
            b->oom = true;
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

// Does the item's HTML hold an <img tag (any case)?
static bool has_img(const char *html)
{
    for (const char *p = html; (p = strchr(p, '<')) != NULL; p++)
        if (strncasecmp(p, "<img", 4) == 0)
            return true;
    return false;
}

char *rss_page_html(const rss_doc *d, int i, size_t *len)
{
    if (d == NULL || i < 0 || i >= d->nitems) {
        errno = EINVAL;
        return NULL;
    }
    const rss_item *it = &d->items[i];
    sb b = { 0 };
    puts_(&b, "<h1>");
    if (it->link[0] != '\0') {
        puts_(&b, "<a href=\"");
        put_escaped(&b, it->link);
        puts_(&b, "\">");
    }
    put_escaped(&b, it->title[0] != '\0' ? it->title : "(no title)");
    if (it->link[0] != '\0')
        puts_(&b, "</a>");
    puts_(&b, "</h1>");

    char when[32] = "";
    if (it->date != 0) {
        struct tm tm;
        if (localtime_r(&it->date, &tm) != NULL)
            strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tm);
    } else {
        snprintf(when, sizeof when, "%.31s", it->date_raw);
    }
    if (when[0] != '\0' || it->author[0] != '\0') {
        puts_(&b, "<p><i>");
        put_escaped(&b, when);
        if (when[0] != '\0' && it->author[0] != '\0')
            puts_(&b, " - ");
        put_escaped(&b, it->author);
        puts_(&b, "</i></p>");
    }
    puts_(&b, "<hr>");
    if (it->image[0] != '\0' && !has_img(it->html)) {   // the feed's picture, when the body has none
        puts_(&b, "<p><img src=\"");
        put_escaped(&b, it->image);
        puts_(&b, "\" alt=\"\"></p>");
    }
    puts_(&b, it->html);
    if (it->truncated)
        puts_(&b, "<p><i>(cut: the item was longer than 64 KB)</i></p>");
    if (b.oom) {
        free(b.p);
        errno = ENOMEM;
        return NULL;
    }
    if (len != NULL)
        *len = b.len;
    return b.p;
}

void rss_date_text(time_t date, const char *raw, time_t now, char *out, size_t size)
{
    out[0] = '\0';
    if (date == 0) {
        snprintf(out, size, "%.30s", raw);
        return;
    }
    struct tm tm, cur;
    if (localtime_r(&date, &tm) == NULL || localtime_r(&now, &cur) == NULL)
        return;
    const char *fmt = "%Y-%m-%d %H:%M";
    if (tm.tm_year == cur.tm_year)
        fmt = tm.tm_yday == cur.tm_yday ? "%H:%M" : "%b %d %H:%M";
    strftime(out, size, fmt, &tm);
}

static int today_cmp(const void *a, const void *b)
{
    const rss_today_ref *x = a, *y = b;
    if (x->date != y->date)
        return x->date > y->date ? -1 : 1;
    if (x->feed != y->feed)
        return x->feed - y->feed;
    return x->item - y->item;
}

int rss_today_items(const rss_doc *const *docs, int n, time_t now, rss_today_ref *out, int max)
{
    struct tm cur, tm;
    int count = 0;
    if (localtime_r(&now, &cur) == NULL)
        return 0;
    for (int f = 0; f < n; f++) {
        if (docs[f] == NULL)
            continue;
        for (int k = 0; k < docs[f]->nitems && count < max; k++) {
            time_t d = docs[f]->items[k].date;
            if (d == 0 || localtime_r(&d, &tm) == NULL)
                continue;
            if (tm.tm_year == cur.tm_year && tm.tm_yday == cur.tm_yday)
                out[count++] = (rss_today_ref){ f, k, d };
        }
    }
    qsort(out, (size_t)count, sizeof *out, today_cmp);
    return count;
}
