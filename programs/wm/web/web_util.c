// web_util.c: see web_util.h.
#include "web_util.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <url.h>

// ---- History ----------------------------------------------------------------------------------

void web_hist_init(web_hist *h)
{
    memset(h, 0, sizeof *h);
    h->cur = -1;
    h->next_id = 1;
}

void web_hist_free(web_hist *h)
{
    for (int i = 0; i < h->n; i++)
        free(h->e[i].url);
    web_hist_init(h);
}

int web_hist_visit(web_hist *h, const char *url)
{
    size_t len = strlen(url) + 1;
    char *copy = malloc(len);
    if (copy == NULL)
        return -1;
    memcpy(copy, url, len);
    for (int i = h->cur + 1; i < h->n; i++)
        free(h->e[i].url);
    h->n = h->cur + 1;
    if (h->n == WEB_HIST_MAX) {
        free(h->e[0].url);
        memmove(&h->e[0], &h->e[1], sizeof h->e[0] * (WEB_HIST_MAX - 1));
        h->n--;
    }
    h->e[h->n].url = copy;
    h->e[h->n].scroll = 0;
    h->e[h->n].id = h->next_id++;
    h->cur = h->n++;
    return 0;
}

void web_hist_set_scroll(web_hist *h, int y)
{
    if (h->cur >= 0)
        h->e[h->cur].scroll = y;
}

int web_hist_ids(const web_hist *h, int *ids)
{
    for (int i = 0; i < h->n; i++)
        ids[i] = h->e[i].id;
    return h->n;
}

const web_hist_entry *web_hist_current(const web_hist *h)
{
    return h->cur >= 0 ? &h->e[h->cur] : NULL;
}

bool web_hist_can_back(const web_hist *h)
{
    return h->cur > 0;
}

bool web_hist_can_forward(const web_hist *h)
{
    return h->cur >= 0 && h->cur + 1 < h->n;
}

const web_hist_entry *web_hist_back(web_hist *h)
{
    return web_hist_can_back(h) ? &h->e[--h->cur] : NULL;
}

const web_hist_entry *web_hist_forward(web_hist *h)
{
    return web_hist_can_forward(h) ? &h->e[++h->cur] : NULL;
}

// ---- Addresses --------------------------------------------------------------------------------

// Length of "scheme:" at the start (letters, digits, + - .), 0 when there is none.
static size_t scheme_colon(const char *s)
{
    size_t i = 0;
    if (!isalpha((unsigned char)s[0]))
        return 0;
    while (isalnum((unsigned char)s[i]) || s[i] == '+' || s[i] == '-' || s[i] == '.')
        i++;
    return s[i] == ':' ? i : 0;
}

static bool is_http(const char *s, size_t n)
{
    return (n == 4 && strncasecmp(s, "http", 4) == 0) || (n == 5 && strncasecmp(s, "https", 5) == 0);
}

int web_address(const char *text, char *out, size_t size)
{
    while (isspace((unsigned char)*text))
        text++;
    size_t len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1]))
        len--;
    if (len == 0) {
        errno = EINVAL;
        return -1;
    }
    int n;
    size_t sc = scheme_colon(text);
    if (len == 11 && strncasecmp(text, "about:blank", 11) == 0)
        n = snprintf(out, size, "about:blank");
    else if (sc > 0 && text[sc + 1] == '/' && text[sc + 2] == '/') {
        if (!is_http(text, sc)) {
            errno = EPROTONOSUPPORT;
            return -1;
        }
        n = snprintf(out, size, "%.*s", (int)len, text);
    } else if (sc > 0 && !(text[sc + 1] >= '0' && text[sc + 1] <= '9')) {
        errno = EPROTONOSUPPORT;     // mailto:x, about:x ("host:80" has a digit after the colon)
        return -1;
    } else {
        n = snprintf(out, size, "https://%.*s", (int)len, text);
    }
    if (n < 0 || (size_t)n >= size) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

static bool unreserved(unsigned char c)
{
    return isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
}

// Appends the words urlencoded to out at *n (space -> '+'); false when it doesn't fit.
static bool put_encoded(char *out, size_t size, size_t *n, const char *s)
{
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        size_t need = unreserved(c) || c == ' ' ? 1 : 3;
        if (*n + need >= size)
            return false;
        if (c == ' ')
            out[(*n)++] = '+';
        else if (unreserved(c))
            out[(*n)++] = (char)c;
        else
            *n += (size_t)snprintf(out + *n, size - *n, "%%%02X", c);
    }
    return true;
}

int web_input(const char *text, const char *search, char *out, size_t size)
{
    while (isspace((unsigned char)*text))
        text++;
    size_t len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1]))
        len--;
    if (len == 0) {
        errno = EINVAL;
        return -1;
    }
    char words[WEB_URL_MAX];
    if (len >= sizeof words) {
        errno = ENAMETOOLONG;
        return -1;
    }
    snprintf(words, sizeof words, "%.*s", (int)len, text);
    size_t sc = scheme_colon(words);
    bool has_scheme = sc > 0 && ((words[sc + 1] == '/' && words[sc + 2] == '/')
                                 || !(words[sc + 1] >= '0' && words[sc + 1] <= '9'));
    bool has_port = sc > 0 && words[sc + 1] >= '0' && words[sc + 1] <= '9';
    bool space = strchr(words, ' ') != NULL;
    bool dot = strchr(words, '.') != NULL;
    if (strcmp(words, "about:blank") == 0 || (!space && (has_scheme || has_port || dot)))
        return web_address(words, out, size);
    if (search == NULL || search[0] == '\0') {
        errno = EINVAL;
        return -1;
    }
    const char *pct = strstr(search, "%s");
    size_t n = pct != NULL ? (size_t)(pct - search) : strlen(search);
    if (n >= size) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(out, search, n);
    if (!put_encoded(out, size, &n, words)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (pct != NULL) {
        size_t rest = strlen(pct + 2);
        if (n + rest >= size) {
            errno = ENAMETOOLONG;
            return -1;
        }
        memcpy(out + n, pct + 2, rest);
        n += rest;
    }
    out[n] = '\0';
    return 0;
}

int web_form_request(const char *page, const char *action, const char *method,
                     const char *data, size_t data_len, web_form_req *out)
{
    char frag[8];
    memset(out, 0, sizeof *out);
    if (web_resolve(page, action[0] != '\0' ? action : page, out->url, sizeof out->url, frag,
                    sizeof frag) < 0)
        return -1;
    out->post = strcasecmp(method, "POST") == 0;
    if (out->post) {
        out->body = data;
        out->body_len = data_len;
        return 0;
    }
    char *q = strchr(out->url, '?');
    if (q != NULL)
        *q = '\0';
    size_t n = strlen(out->url);
    if (n + 1 + data_len >= sizeof out->url) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (data_len > 0) {
        out->url[n++] = '?';
        memcpy(out->url + n, data, data_len);
        n += data_len;
    }
    out->url[n] = '\0';
    return 0;
}

void web_download_name(const char *url, char *out, size_t size)
{
    url_t u;
    if (url_parse(url, &u) != URL_OK || url_filename(&u, out, size) != 0)
        snprintf(out, size, "download");
}

int web_resolve(const char *base, const char *target, char *out, size_t size,
                char *frag, size_t frag_size)
{
    size_t sc = scheme_colon(target);
    if (sc > 0 && !is_http(target, sc)) {
        errno = EPROTONOSUPPORT;
        return -1;
    }
    const char *hash = strchr(target, '#');
    if (frag_size > 0)
        snprintf(frag, frag_size, "%s", hash != NULL ? hash + 1 : "");
    url_t b, u;
    int r;
    if (url_parse(base, &b) == URL_OK) {
        r = url_resolve(&b, target, &u);
    } else {
        char abs[WEB_URL_MAX];
        if (sc == 0) {
            errno = EINVAL;      // a relative link and no page to be relative to
            return -1;
        }
        size_t n = hash != NULL ? (size_t)(hash - target) : strlen(target);
        snprintf(abs, sizeof abs, "%.*s", (int)n, target);
        r = url_parse(abs, &u);
    }
    if (r != URL_OK) {
        errno = EINVAL;
        return -1;
    }
    if (url_format(&u, out, size) != 0) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

// ---- Content-Type -----------------------------------------------------------------------------

void web_content_type(const char *ct, char *type, size_t type_size, char *charset, size_t cs_size)
{
    type[0] = charset[0] = '\0';
    while (isspace((unsigned char)*ct))
        ct++;
    size_t n = strcspn(ct, "; \t");
    if (n >= type_size)
        n = type_size - 1;
    for (size_t i = 0; i < n; i++)
        type[i] = (char)tolower((unsigned char)ct[i]);
    type[n] = '\0';
    const char *p = ct;
    while ((p = strchr(p, ';')) != NULL) {
        p++;
        while (isspace((unsigned char)*p))
            p++;
        if (strncasecmp(p, "charset=", 8) != 0)
            continue;
        p += 8;
        if (*p == '"')
            p++;
        size_t m = strcspn(p, "\"; \t");
        if (m >= cs_size)
            m = cs_size - 1;
        for (size_t i = 0; i < m; i++)
            charset[i] = (char)tolower((unsigned char)p[i]);
        charset[m] = '\0';
        return;
    }
}

// The formats <image.h> reads, by the names servers use for them.
static const struct {
    const char *ext, *type;
} picture_types[] = {
    { ".png", "image/png" },  { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" },
    { ".gif", "image/gif" },  { ".bmp", "image/bmp" },  { ".bmp", "image/x-ms-bmp" },
    { ".jpg", "image/pjpeg" },
};

void web_guess_type(char *type, size_t type_size, const char *url)
{
    if (type[0] != '\0' && strcmp(type, "application/octet-stream") != 0)
        return;
    size_t n = strcspn(url, "?#");
    for (size_t i = 0; i < sizeof picture_types / sizeof picture_types[0]; i++) {
        size_t e = strlen(picture_types[i].ext);
        if (n > e && strncasecmp(url + n - e, picture_types[i].ext, e) == 0) {
            snprintf(type, type_size, "%s", picture_types[i].type);
            return;
        }
    }
}

web_kind web_kind_of(const char *type, const char *body, size_t len)
{
    if (strcmp(type, "text/html") == 0 || strcmp(type, "application/xhtml+xml") == 0)
        return WEB_HTML;
    if (strcmp(type, "text/plain") == 0)
        return WEB_TEXT;
    if (strcmp(type, "text/markdown") == 0)
        return WEB_MARKDOWN;
    for (size_t i = 0; i < sizeof picture_types / sizeof picture_types[0]; i++)
        if (strcmp(type, picture_types[i].type) == 0)
            return WEB_IMAGE;
    if (type[0] == '\0') {
        size_t i = 0;
        while (i < len && isspace((unsigned char)body[i]))
            i++;
        return i < len && body[i] == '<' ? WEB_HTML : WEB_TEXT;
    }
    return WEB_OTHER;
}

// ---- Pages --------------------------------------------------------------------------------------

typedef struct {
    char *p;
    size_t n, cap;
    bool oom;
} buf_t;

static void put(buf_t *b, const char *s, size_t n)
{
    if (b->oom)
        return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap != 0 ? b->cap : 256;
        while (cap < b->n + n + 1)
            cap *= 2;
        char *q = realloc(b->p, cap);
        if (q == NULL) {
            b->oom = true;
            return;
        }
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}

static void puts_(buf_t *b, const char *s)
{
    put(b, s, strlen(s));
}

static void put_escaped(buf_t *b, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        switch (s[i]) {
        case '<': puts_(b, "&lt;"); break;
        case '>': puts_(b, "&gt;"); break;
        case '&': puts_(b, "&amp;"); break;
        case '"': puts_(b, "&quot;"); break;      // attribute values
        default: put(b, s + i, 1);
        }
    }
}

static char *finish(buf_t *b)
{
    if (b->oom) {
        free(b->p);
        errno = ENOMEM;
        return NULL;
    }
    return b->p;      // every page has text, so never NULL here
}

char *web_plain_html(const char *text, size_t len)
{
    buf_t b = { 0 };
    puts_(&b, "<pre>");
    put_escaped(&b, text, len);
    puts_(&b, "</pre>");
    return finish(&b);
}

char *web_image_html(const char *url)
{
    char name[96];
    web_download_name(url, name, sizeof name);
    buf_t b = { 0 };
    puts_(&b, "<html><head><title>");
    put_escaped(&b, name, strlen(name));
    puts_(&b, "</title></head><body><p><img src=\"");
    put_escaped(&b, url, strlen(url));
    puts_(&b, "\" alt=\"");
    put_escaped(&b, name, strlen(name));
    puts_(&b, "\"></p></body></html>");
    return finish(&b);
}

char *web_error_html(const char *url, const char *msg)
{
    buf_t b = { 0 };
    puts_(&b, "<html><head><title>Can't load the page</title></head><body><h1>Can't load the page</h1><p><code>");
    put_escaped(&b, url, strlen(url));
    puts_(&b, "</code></p><p>");
    put_escaped(&b, msg, strlen(msg));
    puts_(&b, "</p></body></html>");
    return finish(&b);
}

char *web_notice_html(const char *title, const char *line)
{
    buf_t b = { 0 };
    puts_(&b, "<html><head><title>");
    put_escaped(&b, title, strlen(title));
    puts_(&b, "</title></head><body><h1>");
    put_escaped(&b, title, strlen(title));
    puts_(&b, "</h1><p>");
    put_escaped(&b, line, strlen(line));
    puts_(&b, "</p></body></html>");
    return finish(&b);
}
