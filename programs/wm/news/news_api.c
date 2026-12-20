// news_api.c: see news_api.h.
#include "news_api.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"

const news_section news_sections[] = {
    { "Latest", NULL },
    { "World", "world" },
    { "UK", "uk-news" },
    { "US", "us-news" },
    { "Politics", "politics" },
    { "Business", "business" },
    { "Technology", "technology" },
    { "Science", "science" },
    { "Environment", "environment" },
    { "Sport", "sport" },
    { "Football", "football" },
    { "Culture", "culture" },
    { "Film", "film" },
    { "Music", "music" },
    { "Books", "books" },
    { "Opinion", "commentisfree" },
    { "Life & style", "lifeandstyle" },
};
const int news_section_count = (int)(sizeof news_sections / sizeof news_sections[0]);

// ---- URLs ---------------------------------------------------------------------------------------

typedef struct { char *p; size_t len, cap; int bad; } sb;

static void sb_put(sb *b, const char *s, size_t n)
{
    if (b->bad)
        return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap != 0 ? b->cap : 128;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *q = realloc(b->p, cap);
        if (q == NULL) {
            b->bad = 1;
            return;
        }
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = '\0';
}

static void sb_str(sb *b, const char *s) { sb_put(b, s, strlen(s)); }

// s as one query value; slash too when path is set (an article id keeps its slashes).
static void sb_encoded(sb *b, const char *s, int keep_slash)
{
    static const char hex[] = "0123456789ABCDEF";
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || (keep_slash && c == '/')) {
            char ch = (char)c;
            sb_put(b, &ch, 1);
        } else {
            char t[3] = { '%', hex[c >> 4], hex[c & 15] };
            sb_put(b, t, 3);
        }
    }
}

static char *sb_done(sb *b)
{
    if (b->bad) {
        free(b->p);
        errno = ENOMEM;
        return NULL;
    }
    return b->p;
}

char *news_url_list(const char *base, const char *key, const char *section_id,
                    const char *query, int page)
{
    if (key == NULL || (section_id != NULL && query != NULL)) {
        errno = EINVAL;
        return NULL;
    }
    sb b = { 0 };
    char num[16];
    sb_str(&b, base != NULL ? base : NEWS_API_DEFAULT_BASE);
    sb_str(&b, "/search?api-key=");
    sb_encoded(&b, key, 0);
    snprintf(num, sizeof num, "%d", NEWS_PAGE_SIZE);
    sb_str(&b, "&format=json&page-size=");
    sb_str(&b, num);
    snprintf(num, sizeof num, "%d", page < 1 ? 1 : page);
    sb_str(&b, "&page=");
    sb_str(&b, num);
    sb_str(&b, "&order-by=newest&show-fields=trailText");
    if (section_id != NULL) {
        sb_str(&b, "&section=");
        sb_encoded(&b, section_id, 0);
    } else if (query != NULL) {
        sb_str(&b, "&q=");
        sb_encoded(&b, query, 0);
    }
    return sb_done(&b);
}

char *news_url_article(const char *base, const char *key, const char *id)
{
    if (key == NULL || id == NULL || id[0] == '\0') {
        errno = EINVAL;
        return NULL;
    }
    sb b = { 0 };
    sb_str(&b, base != NULL ? base : NEWS_API_DEFAULT_BASE);
    sb_str(&b, "/");
    sb_encoded(&b, id, 1);
    sb_str(&b, "?api-key=");
    sb_encoded(&b, key, 0);
    sb_str(&b, "&format=json&show-fields=headline,standfirst,byline,main,body");
    return sb_done(&b);
}

// ---- JSON ---------------------------------------------------------------------------------------

static void set_err(char *err, size_t n, const char *msg)
{
    if (err != NULL && n > 0)
        snprintf(err, n, "%s", msg);
}

// A string member, copied; "" when absent or not a string. NULL only on ENOMEM.
static char *str_of(const cJSON *obj, const char *name)
{
    const cJSON *v = cJSON_IsObject(obj) ? cJSON_GetObjectItemCaseSensitive(obj, name) : NULL;
    return strdup(cJSON_IsString(v) && v->valuestring != NULL ? v->valuestring : "");
}

// Days since 1970-01-01 of a proleptic Gregorian date (Howard Hinnant's days_from_civil).
// There is no timegm in the ABI.
static long long days_from_civil(long y, unsigned m, unsigned d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (long long)era * 146097 + (long long)doe - 719468;
}

// RFC 3339 "2026-12-19T10:00:00Z" (a fraction and a numeric offset are accepted) to time_t; 0 if not.
static time_t parse_date(const char *s)
{
    int y, mo, d, h, mi, sec;
    int n = 0;
    if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &sec, &n) != 6 || n != 19)
        return 0;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 60)
        return 0;
    const char *p = s + 19;
    if (*p == '.') {
        p++;
        while (isdigit((unsigned char)*p))
            p++;
    }
    long off = 0;
    if (*p == '+' || *p == '-') {
        int oh, om;
        if (sscanf(p + 1, "%2d:%2d", &oh, &om) != 2)
            return 0;
        off = (oh * 60L + om) * 60;
        if (*p == '-')
            off = -off;
    } else if (*p != 'Z' && *p != '\0') {
        return 0;
    }
    time_t t = (time_t)(days_from_civil(y, (unsigned)mo, (unsigned)d) * 86400LL + h * 3600 + mi * 60 + sec);
    return t - off;
}

static time_t date_of(const cJSON *obj, const char *name)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, name);
    return cJSON_IsString(v) && v->valuestring != NULL ? parse_date(v->valuestring) : 0;
}

// Parse json and find the "response" object; on an error answer say why. NULL: err is set
// and *root is NULL, or *root is set for the caller to delete (never NULL then).
static const cJSON *open_response(const char *json, size_t len, cJSON **root, char *err, size_t n)
{
    *root = cJSON_ParseWithLength(json, len);
    if (*root == NULL) {
        const char *at = cJSON_GetErrorPtr();
        char m[48];
        snprintf(m, sizeof m, "bad JSON at byte %ld", at != NULL && at >= json ? (long)(at - json) : (long)len);
        set_err(err, n, m);
        return NULL;
    }
    const cJSON *resp = cJSON_GetObjectItemCaseSensitive(*root, "response");
    // A bad key answers {"message":"Unauthorized"}, with no "response".
    const cJSON *top = resp != NULL ? resp : *root;
    const cJSON *status = cJSON_GetObjectItemCaseSensitive(top, "status");
    const cJSON *msg = cJSON_GetObjectItemCaseSensitive(top, "message");
    if (!cJSON_IsObject(resp) || (cJSON_IsString(status) && strcmp(status->valuestring, "ok") != 0)
        || (resp == NULL && cJSON_IsString(msg))) {
        char m[200];
        snprintf(m, sizeof m, "API error: %.150s", cJSON_IsString(msg) ? msg->valuestring : "no response");
        set_err(err, n, m);
        cJSON_Delete(*root);
        *root = NULL;
        return NULL;
    }
    return resp;
}

void news_list_free(news_list *l)
{
    for (int i = 0; i < l->n; i++) {
        free(l->v[i].id);
        free(l->v[i].title);
        free(l->v[i].url);
        free(l->v[i].trail);
    }
    free(l->v);
    memset(l, 0, sizeof *l);
}

int news_parse_list(const char *json, size_t len, news_list *out, char *err, size_t err_size)
{
    memset(out, 0, sizeof *out);
    cJSON *root;
    const cJSON *resp = open_response(json, len, &root, err, err_size);
    if (resp == NULL)
        return -1;
    const cJSON *results = cJSON_GetObjectItemCaseSensitive(resp, "results");
    if (!cJSON_IsArray(results)) {
        set_err(err, err_size, "no results field");
        cJSON_Delete(root);
        return -1;
    }
    int count = cJSON_GetArraySize(results);
    out->v = calloc((size_t)(count > 0 ? count : 1), sizeof *out->v);
    if (out->v == NULL)
        goto nomem;
    const cJSON *it;
    cJSON_ArrayForEach(it, results) {
        if (!cJSON_IsObject(it))
            continue;
        news_head *h = &out->v[out->n++];
        h->id = str_of(it, "id");
        h->title = str_of(it, "webTitle");
        h->url = str_of(it, "webUrl");
        h->trail = str_of(cJSON_GetObjectItemCaseSensitive(it, "fields"), "trailText");
        h->date = date_of(it, "webPublicationDate");
        if (h->id == NULL || h->title == NULL || h->url == NULL || h->trail == NULL)
            goto nomem;
    }
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(resp, "currentPage");
    out->page = cJSON_IsNumber(p) ? (int)p->valuedouble : 1;
    p = cJSON_GetObjectItemCaseSensitive(resp, "pages");
    out->pages = cJSON_IsNumber(p) ? (int)p->valuedouble : 1;
    cJSON_Delete(root);
    return 0;
nomem:
    news_list_free(out);
    cJSON_Delete(root);
    set_err(err, err_size, "out of memory");
    return -1;
}

void news_article_free(news_article *a)
{
    free(a->id);
    free(a->url);
    free(a->headline);
    free(a->standfirst);
    free(a->byline);
    free(a->main);
    free(a->body);
    memset(a, 0, sizeof *a);
}

int news_parse_article(const char *json, size_t len, news_article *out, char *err, size_t err_size)
{
    memset(out, 0, sizeof *out);
    cJSON *root;
    const cJSON *resp = open_response(json, len, &root, err, err_size);
    if (resp == NULL)
        return -1;
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(resp, "content");
    if (!cJSON_IsObject(c)) {
        set_err(err, err_size, "no content field");
        cJSON_Delete(root);
        return -1;
    }
    const cJSON *f = cJSON_GetObjectItemCaseSensitive(c, "fields");
    out->id = str_of(c, "id");
    out->url = str_of(c, "webUrl");
    out->headline = str_of(f, "headline");
    out->standfirst = str_of(f, "standfirst");
    out->byline = str_of(f, "byline");
    out->main = str_of(f, "main");
    out->body = str_of(f, "body");
    out->date = date_of(c, "webPublicationDate");
    // The headline falls back to the plain title.
    if (out->headline != NULL && out->headline[0] == '\0') {
        free(out->headline);
        out->headline = str_of(c, "webTitle");
    }
    cJSON_Delete(root);
    if (out->id == NULL || out->url == NULL || out->headline == NULL || out->standfirst == NULL
        || out->byline == NULL || out->main == NULL || out->body == NULL) {
        news_article_free(out);
        set_err(err, err_size, "out of memory");
        return -1;
    }
    return 0;
}

// ---- Links --------------------------------------------------------------------------------------

char *news_id_from_url(const char *url)
{
    if (url == NULL)
        return NULL;
    const char *p;
    if (strncasecmp(url, "https://", 8) == 0)
        p = url + 8;
    else if (strncasecmp(url, "http://", 7) == 0)
        p = url + 7;
    else
        return NULL;
    size_t hl = strcspn(p, "/?#:");
    static const char *const hosts[] = { "www.theguardian.com", "theguardian.com", "www.guardian.co.uk",
                                          "guardian.co.uk" };
    int ok = 0;
    for (size_t i = 0; i < sizeof hosts / sizeof hosts[0]; i++)
        if (strlen(hosts[i]) == hl && strncasecmp(p, hosts[i], hl) == 0)
            ok = 1;
    if (!ok || p[hl] != '/')
        return NULL;
    const char *path = p + hl + 1;
    size_t n = strcspn(path, "?#");
    while (n > 0 && path[n - 1] == '/')
        n--;
    if (n == 0)
        return NULL;
    char *id = malloc(n + 1);   // no strndup in the ABI
    if (id == NULL)
        return NULL;
    memcpy(id, path, n);
    id[n] = '\0';
    return id;
}
