// httpd's folder listing (task 8.6b2); see httpd_list.h. Host-tested.
#include "httpd_list.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "httpd_path.h"

void httpd_buf_add(httpd_buf_t *b, const char *s, size_t n)
{
    if (b->oom)
        return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 1024;
        while (b->len + n + 1 > cap)
            cap *= 2;
        char *p = realloc(b->data, cap);
        if (p == NULL) {
            b->oom = 1;
            return;
        }
        b->data = p;
        b->cap = cap;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void httpd_buf_printf(httpd_buf_t *b, const char *fmt, ...)
{
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof tmp) {   // only short formatted pieces go through here
        b->oom = 1;
        return;
    }
    httpd_buf_add(b, tmp, (size_t)n);
}

void httpd_buf_free(httpd_buf_t *b)
{
    free(b->data);
    memset(b, 0, sizeof *b);
}

static void add_text(httpd_buf_t *b, const char *s)
{
    httpd_buf_add(b, s, strlen(s));
}

static void add_escaped(httpd_buf_t *b, const char *s)
{
    for (; *s; s++) {
        switch (*s) {
        case '&': add_text(b, "&amp;"); break;
        case '<': add_text(b, "&lt;"); break;
        case '>': add_text(b, "&gt;"); break;
        case '"': add_text(b, "&quot;"); break;
        case '\'': add_text(b, "&#39;"); break;
        default: httpd_buf_add(b, s, 1); break;
        }
    }
}

static void add_encoded(httpd_buf_t *b, const char *s)
{
    char enc[3 * 256 + 1];
    if (httpd_path_encode(s, enc, sizeof enc) < 0) {
        b->oom = 1;   // names are shorter than 256 bytes
        return;
    }
    add_text(b, enc);
}

void httpd_size_text(unsigned long size, char *out, size_t outsz)
{
    if (size < 1024) {
        snprintf(out, outsz, "%lu B", size);
    } else if (size < 1024ul * 1024) {
        unsigned long tenths = size * 10 / 1024;
        snprintf(out, outsz, "%lu.%lu KB", tenths / 10, tenths % 10);
    } else {
        unsigned long tenths = (unsigned long)((unsigned long long)size * 10 / (1024 * 1024));
        snprintf(out, outsz, "%lu.%lu MB", tenths / 10, tenths % 10);
    }
}

static int entry_cmp(const void *pa, const void *pb)
{
    const httpd_entry_t *a = pa, *b = pb;
    if (a->is_dir != b->is_dir)
        return b->is_dir - a->is_dir;
    return strcmp(a->name, b->name);
}

static const char style[] =
    "<style>\n"
    "body{font-family:sans-serif;margin:1em 2em}\n"
    "table{border-collapse:collapse}\n"
    "td,th{padding:2px 1em 2px 0;text-align:left}\n"
    "td.size{text-align:right}\n"
    "a{text-decoration:none}\n"
    "</style>\n";

int httpd_list(const char *path, httpd_entry_t *e, size_t n, httpd_buf_t *out)
{
    qsort(e, n, sizeof *e, entry_cmp);
    add_text(out, "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>");
    add_escaped(out, path);
    add_text(out, "</title>\n");
    add_text(out, style);
    add_text(out, "</head>\n<body>\n<h1>");
    add_escaped(out, path);
    add_text(out, "</h1>\n");
    if (strcmp(path, "/") != 0)
        add_text(out, "<p><a href=\"../\">Parent folder</a></p>\n");
    add_text(out, "<table>\n<tr><th>Name</th><th>Size</th><th>Modified</th></tr>\n");
    for (size_t i = 0; i < n; i++) {
        add_text(out, "<tr data-name=\"");
        add_escaped(out, e[i].name);
        add_text(out, e[i].is_dir ? "\" data-dir=\"1\"><td><a href=\"" : "\" data-dir=\"0\"><td><a href=\"");
        add_encoded(out, e[i].name);
        add_text(out, e[i].is_dir ? "/\">" : "\">");
        add_escaped(out, e[i].name);
        add_text(out, e[i].is_dir ? "/</a></td><td class=\"size\"></td><td>" : "</a></td><td class=\"size\">");
        if (!e[i].is_dir) {
            char size[16];
            httpd_size_text(e[i].size, size, sizeof size);
            add_text(out, size);
            add_text(out, "</td><td>");
        }
        struct tm tm;
        char date[20] = "";
        if (localtime_r(&e[i].mtime, &tm) != NULL)
            strftime(date, sizeof date, "%Y-%m-%d %H:%M", &tm);
        add_text(out, date);
        add_text(out, "</td></tr>\n");
    }
    add_text(out, "</table>\n<!-- page script -->\n</body>\n</html>\n");
    return out->oom ? -1 : 0;
}
