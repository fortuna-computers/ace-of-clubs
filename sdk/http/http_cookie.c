// Cookie jar (task 14.3c). See http_cookie.h.
#include "http_cookie.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "url.h"

typedef struct {
    char *name, *value;
    char domain[URL_HOST_MAX];  // lower case, no leading dot
    char path[URL_TARGET_MAX];
    time_t expires;             // 0: a session cookie
    int host_only;              // matches only domain itself, not its subdomains
    int secure, httponly;
    unsigned long seq;          // creation order: the oldest goes first when the jar is full
} cookie_t;

struct http_jar {
    cookie_t **v;
    int n;
    unsigned long seq;
};

http_jar *http_jar_new(void)
{
    return calloc(1, sizeof(http_jar));
}

static void cookie_free(cookie_t *c)
{
    if (c != NULL) {
        free(c->name);
        free(c->value);
        free(c);
    }
}

void http_jar_free(http_jar *jar)
{
    if (jar == NULL)
        return;
    for (int i = 0; i < jar->n; i++)
        cookie_free(jar->v[i]);
    free(jar->v);
    free(jar);
}

int http_jar_count(const http_jar *jar)
{
    return jar->n;
}

static void remove_at(http_jar *jar, int i)
{
    cookie_free(jar->v[i]);
    jar->v[i] = jar->v[--jar->n];
}

static int is_expired(const cookie_t *c, time_t now)
{
    return c->expires != 0 && c->expires <= now;
}

static void purge(http_jar *jar, time_t now)
{
    for (int i = 0; i < jar->n;)
        if (is_expired(jar->v[i], now))
            remove_at(jar, i);
        else
            i++;
}

// Adds c (taking it over), replacing a cookie with the same name, domain and path; drops the
// oldest when the jar is full.
static int add(http_jar *jar, cookie_t *c, time_t now)
{
    for (int i = 0; i < jar->n; i++) {
        cookie_t *o = jar->v[i];
        if (strcmp(o->name, c->name) == 0 && strcmp(o->domain, c->domain) == 0 && strcmp(o->path, c->path) == 0) {
            c->seq = o->seq;        // a replacement keeps the original creation time
            cookie_free(o);
            jar->v[i] = c;
            return 0;
        }
    }
    if (jar->n >= HTTP_JAR_MAX) {
        purge(jar, now);
        if (jar->n >= HTTP_JAR_MAX) {
            int oldest = 0;
            for (int i = 1; i < jar->n; i++)
                if (jar->v[i]->seq < jar->v[oldest]->seq)
                    oldest = i;
            remove_at(jar, oldest);
        }
    }
    cookie_t **nv = realloc(jar->v, sizeof *nv * (size_t)(jar->n + 1));
    if (nv == NULL) {
        cookie_free(c);
        errno = ENOMEM;
        return -1;
    }
    jar->v = nv;
    c->seq = ++jar->seq;
    jar->v[jar->n++] = c;
    return 0;
}

// --- dates

static long days_from_civil(long y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

// "Wed, 21 Oct 2026 07:28:00 GMT" and the old "Wed, 21-Oct-26 07:28:00 GMT". 0 on a failure.
static time_t parse_date(const char *s)
{
    static const char months[] = "janfebmaraprmayjunjulaugsepoctnovdec";
    char buf[64];
    size_t n = strlen(s);
    if (n >= sizeof buf)
        return 0;
    for (size_t i = 0; i <= n; i++)
        buf[i] = s[i] == '-' || s[i] == ',' ? ' ' : s[i];
    const char *p = buf;
    while (*p != '\0' && !isdigit((unsigned char)*p))    // skips the weekday
        p++;
    char *end;
    long day = strtol(p, &end, 10);
    char mon[4] = "";
    while (*end == ' ')
        end++;
    for (int i = 0; i < 3 && isalpha((unsigned char)end[i]); i++)
        mon[i] = end[i];
    if (strlen(mon) != 3)
        return 0;
    end += 3;
    while (isalpha((unsigned char)*end))        // "January"
        end++;
    long year = strtol(end, &end, 10);
    long h = strtol(end, &end, 10);
    long mi = *end == ':' ? strtol(end + 1, &end, 10) : -1;
    long sec = *end == ':' ? strtol(end + 1, &end, 10) : -1;
    if (day < 1 || h < 0 || mi < 0 || sec < 0)
        return 0;
    for (int i = 0; i < 3; i++)
        mon[i] = (char)tolower((unsigned char)mon[i]);
    const char *m = strstr(months, mon);
    if (m == NULL || (m - months) % 3 != 0)
        return 0;
    if (year < 100)
        year += year >= 70 ? 1900 : 2000;
    if (day < 1 || day > 31 || h > 23 || mi > 59 || sec > 60)
        return 0;
    long t = days_from_civil(year, (int)(m - months) / 3 + 1, day) * 86400L + h * 3600L + mi * 60L + sec;
    return t > 0 ? (time_t)t : 0;
}

// --- Set-Cookie

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
        e--;
    *e = '\0';
    return s;
}

static int is_ip_literal(const char *host)
{
    if (strchr(host, ':') != NULL)
        return 1;
    for (const char *p = host; *p != '\0'; p++)
        if (!isdigit((unsigned char)*p) && *p != '.')
            return 0;
    return 1;
}

static int host_matches(const char *host, const char *domain)
{
    size_t h = strlen(host), d = strlen(domain);
    if (strcmp(host, domain) == 0)
        return 1;
    return h > d && host[h - d - 1] == '.' && strcmp(host + h - d, domain) == 0 && !is_ip_literal(host);
}

// The directory of the request path, up to its last slash (RFC 6265 5.1.4).
static void default_path(const char *target, char *out, size_t size)
{
    size_t len = strcspn(target, "?");
    size_t slash = len;
    while (slash > 0 && target[slash - 1] != '/')
        slash--;
    if (slash <= 1) {
        snprintf(out, size, "/");
        return;
    }
    snprintf(out, size, "%.*s", (int)(slash - 1), target);
}

int http_jar_set(http_jar *jar, const char *url, const char *set_cookie, time_t now)
{
    url_t u;
    if (url_parse(url, &u) != URL_OK) {
        errno = EINVAL;
        return -1;
    }
    char *line = strdup(set_cookie);
    if (line == NULL) {
        errno = ENOMEM;
        return -1;
    }
    cookie_t *c = calloc(1, sizeof *c);
    if (c == NULL) {
        free(line);
        errno = ENOMEM;
        return -1;
    }
    char *attrs = strchr(line, ';');
    if (attrs != NULL)
        *attrs++ = '\0';
    char *eq = strchr(line, '=');
    if (eq == NULL) {
        errno = EINVAL;
        goto reject;
    }
    *eq = '\0';
    char *name = trim(line), *value = trim(eq + 1);
    if (name[0] == '\0') {
        errno = EINVAL;
        goto reject;
    }
    c->name = strdup(name);
    c->value = strdup(value);
    if (c->name == NULL || c->value == NULL) {
        errno = ENOMEM;
        goto reject;
    }
    for (char *p = u.host; *p != '\0'; p++)
        *p = (char)tolower((unsigned char)*p);
    snprintf(c->domain, sizeof c->domain, "%s", u.host);
    c->host_only = 1;
    default_path(u.target, c->path, sizeof c->path);

    int have_max_age = 0;
    time_t max_age_expires = 0, date_expires = 0;
    while (attrs != NULL && *attrs != '\0') {
        char *next = strchr(attrs, ';');
        if (next != NULL)
            *next++ = '\0';
        char *key = trim(attrs), *val = "";
        char *e = strchr(key, '=');
        if (e != NULL) {
            *e = '\0';
            key = trim(key);
            val = trim(e + 1);
        }
        if (strcasecmp(key, "Domain") == 0) {
            if (*val == '.')
                val++;
            if (*val != '\0') {
                char d[URL_HOST_MAX];
                snprintf(d, sizeof d, "%s", val);
                for (char *p = d; *p != '\0'; p++)
                    *p = (char)tolower((unsigned char)*p);
                // No public-suffix list: a Domain with no dot inside ("com", "localhost") is refused.
                int dotted = strchr(d, '.') != NULL && d[strlen(d) - 1] != '.';
                if (!dotted || !host_matches(u.host, d)) {
                    errno = EINVAL;
                    goto reject;
                }
                snprintf(c->domain, sizeof c->domain, "%s", d);
                c->host_only = 0;
            }
        } else if (strcasecmp(key, "Path") == 0) {
            if (*val == '/')
                snprintf(c->path, sizeof c->path, "%s", val);
        } else if (strcasecmp(key, "Max-Age") == 0) {
            char *end;
            long v = strtol(val, &end, 10);
            if (end != val && *end == '\0') {
                have_max_age = 1;
                max_age_expires = v <= 0 ? 1 : now + v;    // 1: long past
            }
        } else if (strcasecmp(key, "Expires") == 0) {
            time_t t = parse_date(val);
            date_expires = t != 0 ? t : 1;                  // an unparsable date: expired
        } else if (strcasecmp(key, "Secure") == 0) {
            c->secure = 1;
        } else if (strcasecmp(key, "HttpOnly") == 0) {
            c->httponly = 1;
        }
        attrs = next;
    }
    c->expires = have_max_age ? max_age_expires : date_expires;
    if (c->host_only == 0 && c->domain[0] == '\0') {
        errno = EINVAL;
        goto reject;
    }
    free(line);
    if (c->expires != 0 && c->expires <= now) {      // a deletion
        for (int i = 0; i < jar->n; i++) {
            cookie_t *o = jar->v[i];
            if (strcmp(o->name, c->name) == 0 && strcmp(o->domain, c->domain) == 0 && strcmp(o->path, c->path) == 0) {
                remove_at(jar, i);
                break;
            }
        }
        cookie_free(c);
        return 0;
    }
    return add(jar, c, now);
reject:
    free(line);
    cookie_free(c);
    return -1;
}

// --- Cookie

static int path_matches(const char *req, size_t req_len, const char *cpath)
{
    size_t cl = strlen(cpath);
    if (req_len < cl || strncmp(req, cpath, cl) != 0)
        return 0;
    return req_len == cl || cpath[cl - 1] == '/' || req[cl] == '/';
}

int http_jar_header(http_jar *jar, const char *url, time_t now, char *out, size_t size)
{
    if (size > 0)
        out[0] = '\0';
    url_t u;
    if (url_parse(url, &u) != URL_OK)
        return 0;
    purge(jar, now);
    for (char *p = u.host; *p != '\0'; p++)
        *p = (char)tolower((unsigned char)*p);
    size_t plen = strcspn(u.target, "?");
    int https = strcmp(u.scheme, "https") == 0;

    // Indices of the matching cookies, ordered by longer path, then older.
    int *ix = malloc(sizeof *ix * (size_t)(jar->n + 1));
    if (ix == NULL)
        return 0;
    int m = 0;
    for (int i = 0; i < jar->n; i++) {
        const cookie_t *c = jar->v[i];
        if (c->secure && !https)
            continue;
        if (c->host_only ? strcmp(u.host, c->domain) != 0 : !host_matches(u.host, c->domain))
            continue;
        if (!path_matches(u.target, plen, c->path))
            continue;
        ix[m++] = i;
    }
    for (int i = 1; i < m; i++) {       // insertion sort: m is small
        int k = ix[i], j = i - 1;
        for (; j >= 0; j--) {
            const cookie_t *a = jar->v[ix[j]], *b = jar->v[k];
            size_t la = strlen(a->path), lb = strlen(b->path);
            if (la > lb || (la == lb && a->seq < b->seq))
                break;
            ix[j + 1] = ix[j];
        }
        ix[j + 1] = k;
    }
    size_t used = 0;
    int rc = 0;
    for (int i = 0; i < m && rc == 0; i++) {
        const cookie_t *c = jar->v[ix[i]];
        size_t need = strlen(c->name) + 1 + strlen(c->value) + (i > 0 ? 2 : 0);
        if (used + need + 1 > size) {
            rc = -1;
            break;
        }
        used += (size_t)snprintf(out + used, size - used, "%s%s=%s", i > 0 ? "; " : "", c->name, c->value);
    }
    free(ix);
    if (rc != 0 && size > 0)
        out[0] = '\0';
    return rc != 0 ? -1 : (int)used;
}

// --- cookies.txt

int http_jar_save(const http_jar *jar, const char *path, time_t now)
{
    char tmp[URL_TARGET_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    fputs("# Netscape HTTP Cookie File\n", f);
    int n = 0;
    for (int i = 0; i < jar->n; i++) {
        const cookie_t *c = jar->v[i];
        if (c->expires == 0 || c->expires <= now)
            continue;
        fprintf(f, "%s%s%s\t%s\t%s\t%s\t%lld\t%s\t%s\n", c->httponly ? "#HttpOnly_" : "",
                c->host_only ? "" : ".", c->domain, c->host_only ? "FALSE" : "TRUE", c->path,
                c->secure ? "TRUE" : "FALSE", (long long)c->expires, c->name, c->value);
        n++;
    }
    int bad = ferror(f);
    if (fclose(f) != 0 || bad) {
        int e = errno != 0 ? errno : EIO;
        remove(tmp);
        errno = e;
        return -1;
    }
    if (rename(tmp, path) != 0) {
        int e = errno;
        remove(tmp);
        errno = e;
        return -1;
    }
    return n;
}

int http_jar_load(http_jar *jar, const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL)
        return -1;
    char line[URL_HOST_MAX + URL_TARGET_MAX + 4200];
    int n = 0;
    while (fgets(line, sizeof line, f) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';     // not trim(): an empty value ends in a tab
        char *p = line;
        int httponly = 0;
        if (strncmp(p, "#HttpOnly_", 10) == 0) {
            httponly = 1;
            p += 10;
        } else if (*p == '#' || *p == '\0') {
            continue;
        }
        char *f7[7];
        int k = 0;
        for (char *t = p; k < 7;) {
            f7[k++] = t;
            t = strchr(t, '\t');
            if (t == NULL)
                break;
            *t++ = '\0';
        }
        if (k != 7)     // domain, subdomains, path, secure, expires, name, value
            continue;
        char *dom = f7[0];
        int host_only = *dom != '.';
        if (*dom == '.')
            dom++;
        if (dom[0] == '\0' || f7[2][0] != '/' || f7[5][0] == '\0')
            continue;
        cookie_t *c = calloc(1, sizeof *c);
        if (c == NULL)
            break;
        c->name = strdup(f7[5]);
        c->value = strdup(f7[6]);
        if (c->name == NULL || c->value == NULL) {
            cookie_free(c);
            break;
        }
        snprintf(c->domain, sizeof c->domain, "%s", dom);
        snprintf(c->path, sizeof c->path, "%s", f7[2]);
        c->host_only = host_only;
        c->secure = strcmp(f7[3], "TRUE") == 0;
        c->httponly = httponly;
        c->expires = (time_t)strtoll(f7[4], NULL, 10);
        if (add(jar, c, 0) != 0)
            break;
        n++;
    }
    fclose(f);
    return n;
}
