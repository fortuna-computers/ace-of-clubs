// wiki_api.c: see wiki_api.h.
#include "wiki_api.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"

#define API_BASE "https://%s.wikipedia.org/w/api.php?format=json&formatversion=2&"

// ---- URLs ---------------------------------------------------------------------------------------

// Append s to out at *pos as a query/path component. false: it does not fit.
static bool put_encoded(char *out, size_t size, size_t *pos, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == ' ')
            c = '_';
        bool plain = isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
        size_t need = plain ? 1 : 3;
        if (*pos + need >= size)
            return false;
        if (plain) {
            out[(*pos)++] = (char)c;
        } else {
            out[(*pos)++] = '%';
            out[(*pos)++] = hex[c >> 4];
            out[(*pos)++] = hex[c & 15];
        }
    }
    out[*pos] = '\0';
    return true;
}

static bool lang_ok(const char *lang)
{
    if (lang == NULL || lang[0] == '\0' || strlen(lang) >= WIKI_LANG_MAX)
        return false;
    for (const char *p = lang; *p != '\0'; p++)
        if (!isalnum((unsigned char)*p) && *p != '-')
            return false;
    return true;
}

// Build "<API_BASE><query prefix><encoded text><suffix>".
static int build(char *out, size_t size, const char *lang, const char *prefix, const char *text,
                 const char *suffix)
{
    if (!lang_ok(lang) || text == NULL || text[0] == '\0')
        return -1;
    int n = snprintf(out, size, API_BASE "%s", lang, prefix);
    if (n < 0 || (size_t)n >= size)
        return -1;
    size_t pos = (size_t)n;
    if (!put_encoded(out, size, &pos, text))
        return -1;
    n = snprintf(out + pos, size - pos, "%s", suffix);
    return n < 0 || (size_t)n >= size - pos ? -1 : 0;
}

int wiki_url_parse(char *out, size_t size, const char *lang, const char *title)
{
    return build(out, size, lang, "action=parse&page=", title,
                 "&prop=text%7Csections%7Clanglinks%7Cdisplaytitle&redirects=1"
                 "&disableeditsection=1&disabletoc=1&disablelimitreport=1");
}

int wiki_url_outline(char *out, size_t size, const char *lang, const char *title)
{
    return build(out, size, lang, "action=parse&page=", title,
                 "&prop=sections%7Clanglinks%7Cdisplaytitle&redirects=1");
}

int wiki_url_section(char *out, size_t size, const char *lang, const char *title, int index)
{
    char suffix[128];
    if (index < 0)
        return -1;
    snprintf(suffix, sizeof suffix, "&section=%d&prop=text&disableeditsection=1&disablelimitreport=1", index);
    return build(out, size, lang, "action=parse&page=", title, suffix);
}

int wiki_url_suggest(char *out, size_t size, const char *lang, const char *text)
{
    return build(out, size, lang, "action=opensearch&search=", text, "&limit=10&namespace=0");
}

int wiki_url_search(char *out, size_t size, const char *lang, const char *text)
{
    return build(out, size, lang, "action=query&list=search&srlimit=20&srprop=snippet&srsearch=", text, "");
}

int wiki_url_random(char *out, size_t size, const char *lang)
{
    if (!lang_ok(lang))
        return -1;
    int n = snprintf(out, size, API_BASE "action=query&list=random&rnnamespace=0&rnlimit=1", lang);
    return n < 0 || (size_t)n >= size ? -1 : 0;
}

int wiki_url_page(char *out, size_t size, const char *lang, const char *title)
{
    if (!lang_ok(lang) || title == NULL || title[0] == '\0')
        return -1;
    int n = snprintf(out, size, "https://%s.wikipedia.org/wiki/", lang);
    if (n < 0 || (size_t)n >= size)
        return -1;
    size_t pos = (size_t)n;
    return put_encoded(out, size, &pos, title) ? 0 : -1;
}

// ---- Answers ------------------------------------------------------------------------------------

static void set_err(char *err, size_t size, const char *fmt, const char *what)
{
    if (err != NULL && size > 0)
        snprintf(err, size, fmt, what);
}

static char *dup_str(const char *s)
{
    return strdup(s != NULL ? s : "");
}

// The text of a JSON string member, or NULL.
static const char *str_of(const cJSON *obj, const char *name)
{
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(obj, name);
    return cJSON_IsString(m) ? m->valuestring : NULL;
}

// A number that formatversion 2 may still give as a string ("2").
static int int_of(const cJSON *obj, const char *name, int dflt)
{
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (cJSON_IsNumber(m))
        return (int)m->valuedouble;
    if (cJSON_IsString(m))
        return atoi(m->valuestring);
    return dflt;
}

// Plain text of HTML: tags dropped, the few entities a title carries decoded.
static char *plain_text(const char *html)
{
    char *out = malloc(strlen(html) + 1);
    if (out == NULL)
        return NULL;
    size_t n = 0;
    bool in_tag = false;
    for (const char *p = html; *p != '\0'; p++) {
        if (in_tag) {
            in_tag = *p != '>';
        } else if (*p == '<') {
            in_tag = true;
        } else if (*p == '&') {
            static const struct { const char *e; char c; } ent[] = {
                { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&#39;", '\'' },
            };
            bool done = false;
            for (size_t i = 0; i < sizeof ent / sizeof ent[0] && !done; i++) {
                size_t l = strlen(ent[i].e);
                if (strncmp(p, ent[i].e, l) == 0) {
                    out[n++] = ent[i].c;
                    p += l - 1;
                    done = true;
                }
            }
            if (!done)
                out[n++] = '&';
        } else {
            out[n++] = *p;
        }
    }
    out[n] = '\0';
    return out;
}

void wiki_article_free(wiki_article *a)
{
    free(a->title);
    free(a->display);
    free(a->html);
    for (int i = 0; i < a->nlangs; i++)
        free(a->langs[i].title);
    free(a->langs);
    for (int i = 0; i < a->nsections; i++) {
        free(a->sections[i].line);
        free(a->sections[i].anchor);
    }
    free(a->sections);
    memset(a, 0, sizeof *a);
}

// Parse a JSON answer. NULL with err set: -1 (bad JSON, with the byte it stopped at) or -3
// (out of memory: a big answer needs as much again for its parsed copy) in *rc.
static cJSON *parse_json(const char *json, size_t len, int *rc, char *err, size_t err_size)
{
    errno = 0;
    cJSON *root = cJSON_ParseWithLengthOpts(json, len, NULL, 0);
    if (root != NULL)
        return root;
    if (errno == ENOMEM) {
        snprintf(err, err_size, "out of memory (answer of %zu bytes)", len);
        *rc = -3;
    } else {
        const char *at = cJSON_GetErrorPtr();
        size_t n = at != NULL && at >= json && at <= json + len ? (size_t)(at - json) : len;
        snprintf(err, err_size, "the answer is not JSON (byte %zu of %zu)", n, len);
        *rc = -1;
    }
    return NULL;
}

static int read_parse(const char *json, size_t len, bool need_text, wiki_article *out, char *err, size_t err_size)
{
    memset(out, 0, sizeof *out);
    int prc;
    cJSON *root = parse_json(json, len, &prc, err, err_size);
    if (root == NULL)
        return prc;
    const cJSON *e = cJSON_GetObjectItemCaseSensitive(root, "error");
    if (e != NULL) {
        const char *code = str_of(e, "code");
        set_err(err, err_size, "%s", code != NULL ? code : "unknown error");
        cJSON_Delete(root);
        return -2;
    }
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(root, "parse");
    const char *title = str_of(p, "title");
    const char *html = str_of(p, "text");
    if (!need_text && html == NULL)
        html = "";
    if (!cJSON_IsObject(p) || title == NULL || html == NULL) {
        set_err(err, err_size, "the answer has no %s",
                !cJSON_IsObject(p) ? "parse" : title == NULL ? "parse.title" : "parse.text");
        cJSON_Delete(root);
        return -1;
    }
    out->title = dup_str(title);
    out->display = plain_text(str_of(p, "displaytitle") != NULL ? str_of(p, "displaytitle") : title);
    out->html_len = strlen(html);
    out->html = dup_str(html);
    const cJSON *ll = cJSON_GetObjectItemCaseSensitive(p, "langlinks");
    int nl = cJSON_IsArray(ll) ? cJSON_GetArraySize(ll) : 0;
    const cJSON *sec = cJSON_GetObjectItemCaseSensitive(p, "sections");
    int ns = cJSON_IsArray(sec) ? cJSON_GetArraySize(sec) : 0;
    out->langs = calloc((size_t)nl + 1, sizeof *out->langs);
    out->sections = calloc((size_t)ns + 1, sizeof *out->sections);
    if (out->title == NULL || out->display == NULL || out->html == NULL || out->langs == NULL
        || out->sections == NULL) {
        wiki_article_free(out);
        cJSON_Delete(root);
        set_err(err, err_size, "%s", "out of memory");
        return -1;
    }
    const cJSON *it;
    cJSON_ArrayForEach(it, ll) {
        const char *l = str_of(it, "lang"), *t = str_of(it, "title");
        if (l == NULL || t == NULL || strlen(l) >= WIKI_LANG_MAX)
            continue;
        wiki_langlink *d = &out->langs[out->nlangs];
        snprintf(d->lang, sizeof d->lang, "%s", l);
        d->title = dup_str(t);
        if (d->title != NULL)
            out->nlangs++;
    }
    cJSON_ArrayForEach(it, sec) {
        const char *line = str_of(it, "line"), *anchor = str_of(it, "anchor");
        if (line == NULL || anchor == NULL)
            continue;
        wiki_section *d = &out->sections[out->nsections];
        d->level = int_of(it, "level", 2);
        d->index = int_of(it, "index", 0);
        d->line = plain_text(line);
        d->anchor = dup_str(anchor);
        if (d->line != NULL && d->anchor != NULL)
            out->nsections++;
        else {
            free(d->line);
            free(d->anchor);
        }
    }
    cJSON_Delete(root);
    return 0;
}

int wiki_read_parse(const char *json, size_t len, wiki_article *out, char *err, size_t err_size)
{
    return read_parse(json, len, true, out, err, err_size);
}

int wiki_read_outline(const char *json, size_t len, wiki_article *out, char *err, size_t err_size)
{
    return read_parse(json, len, false, out, err, err_size);
}

const wiki_langlink *wiki_article_lang(const wiki_article *a, const char *lang)
{
    for (int i = 0; i < a->nlangs; i++)
        if (strcmp(a->langs[i].lang, lang) == 0)
            return &a->langs[i];
    return NULL;
}

void wiki_free_strings(char **v, int n)
{
    for (int i = 0; i < n; i++)
        free(v[i]);
    free(v);
}

int wiki_read_suggest(const char *json, size_t len, char ***out, int *n, char *err, size_t err_size)
{
    *out = NULL;
    *n = 0;
    int prc;
    cJSON *root = parse_json(json, len, &prc, err, err_size);
    if (root == NULL)
        return prc;
    const cJSON *titles = cJSON_IsArray(root) ? cJSON_GetArrayItem(root, 1) : NULL;
    if (!cJSON_IsArray(titles)) {
        set_err(err, err_size, "%s", "the answer is not [text, [titles], ...]");
        cJSON_Delete(root);
        return -1;
    }
    int count = cJSON_GetArraySize(titles);
    char **v = calloc((size_t)count + 1, sizeof *v);
    if (v == NULL) {
        set_err(err, err_size, "%s", "out of memory");
        cJSON_Delete(root);
        return -1;
    }
    int k = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, titles) {
        if (cJSON_IsString(it) && (v[k] = strdup(it->valuestring)) != NULL)
            k++;
    }
    cJSON_Delete(root);
    *out = v;
    *n = k;
    return 0;
}

// ---- Search and random ---------------------------------------------------------------------------

// Append s to the HTML text in b (*n of *cap used), escaping < > & ". false: out of memory.
static bool html_put(char **b, size_t *n, size_t *cap, const char *s, bool escape)
{
    for (; *s != '\0'; s++) {
        const char *rep = NULL;
        if (escape) {
            switch (*s) {
            case '<': rep = "&lt;"; break;
            case '>': rep = "&gt;"; break;
            case '&': rep = "&amp;"; break;
            case '"': rep = "&quot;"; break;
            }
        }
        size_t l = rep != NULL ? strlen(rep) : 1;
        if (*n + l + 1 > *cap) {
            char *q = realloc(*b, *cap * 2);
            if (q == NULL)
                return false;
            *b = q;
            *cap *= 2;
        }
        memcpy(*b + *n, rep != NULL ? rep : s, l);
        *n += l;
    }
    (*b)[*n] = '\0';
    return true;
}

int wiki_read_search(const char *json, size_t len, const char *query, char **html, size_t *html_len,
                     int *hits, char *err, size_t err_size)
{
    *html = NULL;
    *html_len = 0;
    *hits = 0;
    int prc;
    cJSON *root = parse_json(json, len, &prc, err, err_size);
    if (root == NULL)
        return prc;
    const cJSON *e = cJSON_GetObjectItemCaseSensitive(root, "error");
    if (e != NULL) {
        const char *code = str_of(e, "code");
        set_err(err, err_size, "%s", code != NULL ? code : "unknown error");
        cJSON_Delete(root);
        return -1;
    }
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "query"), "search");
    if (!cJSON_IsArray(list)) {
        set_err(err, err_size, "the answer has no %s", "query.search");
        cJSON_Delete(root);
        return -1;
    }
    size_t cap = 4096, n = 0;
    char *b = malloc(cap);
    bool ok = b != NULL;
    if (ok) {
        b[0] = '\0';
        ok = html_put(&b, &n, &cap, "<h1>Search: ", false) && html_put(&b, &n, &cap, query, true)
             && html_put(&b, &n, &cap, "</h1>", false);
    }
    int count = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, list) {
        const char *title = str_of(it, "title"), *snippet = str_of(it, "snippet");
        char path[WIKI_TITLE_MAX * 3 + 1];
        size_t pos = 0;
        if (!ok)
            break;
        if (title == NULL || !put_encoded(path, sizeof path, &pos, title))
            continue;
        ok = html_put(&b, &n, &cap, "<p><a href=\"/wiki/", false) && html_put(&b, &n, &cap, path, false)
             && html_put(&b, &n, &cap, "\">", false) && html_put(&b, &n, &cap, title, true)
             && html_put(&b, &n, &cap, "</a><br>", false)
             && html_put(&b, &n, &cap, snippet != NULL ? snippet : "", false)
             && html_put(&b, &n, &cap, "</p>", false);
        count++;
    }
    if (ok && count == 0)
        ok = html_put(&b, &n, &cap, "<p>No results.</p>", false);
    cJSON_Delete(root);
    if (!ok) {
        free(b);
        set_err(err, err_size, "%s", "out of memory");
        return -1;
    }
    *html = b;
    *html_len = n;
    *hits = count;
    return 0;
}

int wiki_read_random(const char *json, size_t len, char *title, size_t title_size, char *err, size_t err_size)
{
    int prc;
    cJSON *root = parse_json(json, len, &prc, err, err_size);
    if (root == NULL)
        return prc;
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "query"), "random");
    const char *t = cJSON_IsArray(list) ? str_of(cJSON_GetArrayItem(list, 0), "title") : NULL;
    if (t == NULL || strlen(t) >= title_size) {
        set_err(err, err_size, "the answer has no %s", "query.random[0].title");
        cJSON_Delete(root);
        return -1;
    }
    snprintf(title, title_size, "%s", t);
    cJSON_Delete(root);
    return 0;
}

// ---- Links --------------------------------------------------------------------------------------

// Percent-decode src (len bytes) into out; with underscores: `_` to space. false: no room.
static bool decode(char *out, size_t size, const char *src, size_t len, bool underscores)
{
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        char c = src[i];
        if (c == '%' && i + 2 < len && isxdigit((unsigned char)src[i + 1])
            && isxdigit((unsigned char)src[i + 2])) {
            char h[3] = { src[i + 1], src[i + 2], '\0' };
            c = (char)strtol(h, NULL, 16);
            i += 2;
        } else if (c == '_' && underscores) {
            c = ' ';
        }
        if (n + 1 >= size)
            return false;
        out[n++] = c;
    }
    out[n] = '\0';
    return true;
}

static bool in_list(const char *const *list, size_t n, const char *prefix, size_t len)
{
    for (size_t i = 0; i < n; i++)
        if (strlen(list[i]) == len && strncasecmp(list[i], prefix, len) == 0)
            return true;
    return false;
}

// The file namespaces of the English and Portuguese editions: where a picture links to. Their
// pages (the picture at full size, its author and license) open in the web browser.
static bool is_file_namespace(const char *prefix, size_t len)
{
    static const char *const ns[] = { "File", "Image", "Ficheiro", "Arquivo", "Imagem" };
    return in_list(ns, sizeof ns / sizeof ns[0], prefix, len);
}

// The other namespaces of the English and Portuguese editions (plus Wikipedia's own aliases): a
// title with one of these before its first colon is not an article.
static bool is_namespace(const char *prefix, size_t len)
{
    static const char *const ns[] = {
        "Category", "Categoria", "Help", "Ajuda",
        "Wikipedia", "Wikipédia", "WP", "Template", "Predefinição", "Special", "Especial", "Portal",
        "Talk", "Discussão", "User", "Usuário", "Utilizador", "Module", "Módulo", "MediaWiki",
        "Draft", "Rascunho", "Book", "Wikt", "Commons",
    };
    return in_list(ns, sizeof ns / sizeof ns[0], prefix, len);
}

wiki_link_kind wiki_classify_link(const char *href, char *title, size_t title_size,
                                  char *anchor, size_t anchor_size)
{
    title[0] = '\0';
    anchor[0] = '\0';
    if (href[0] == '#') {
        return decode(anchor, anchor_size, href + 1, strlen(href + 1), false) ? WIKI_LINK_ANCHOR
                                                                              : WIKI_LINK_SKIP;
    }
    if (strstr(href, "redlink=1") != NULL)
        return WIKI_LINK_SKIP;
    const char *t;
    if (strncmp(href, "/wiki/", 6) == 0)
        t = href + 6;
    else if (strncmp(href, "./", 2) == 0)
        t = href + 2;
    else
        return WIKI_LINK_EXTERNAL;
    const char *hash = strchr(t, '#');
    size_t tlen = hash != NULL ? (size_t)(hash - t) : strlen(t);
    if (tlen == 0)
        return WIKI_LINK_SKIP;
    if (!decode(title, title_size, t, tlen, true))
        return WIKI_LINK_SKIP;
    if (hash != NULL && !decode(anchor, anchor_size, hash + 1, strlen(hash + 1), false)) {
        title[0] = '\0';
        return WIKI_LINK_SKIP;
    }
    // A colon with a namespace before it (and no slash earlier) is not an article.
    const char *colon = strchr(title, ':');
    const char *slash = strchr(title, '/');
    if (colon != NULL && (slash == NULL || slash > colon)) {
        size_t plen = (size_t)(colon - title);
        bool file = is_file_namespace(title, plen);
        if (file || is_namespace(title, plen)) {
            title[0] = '\0';
            anchor[0] = '\0';
            return file ? WIKI_LINK_EXTERNAL : WIKI_LINK_SKIP;
        }
    }
    return WIKI_LINK_ARTICLE;
}
