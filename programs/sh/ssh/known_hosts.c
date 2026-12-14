// known_hosts matching and formatting (OpenSSH's format, see known_hosts.h).
#include "known_hosts.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "b64.h"

// Largest key blob we compare: ed25519's is 51 bytes; RSA ones are ~400-800.
#define KH_BLOB_MAX 2048

void kh_host_name(const char *host, int port, char out[KH_NAME_MAX])
{
    if (port == 22)
        snprintf(out, KH_NAME_MAX, "%s", host);
    else
        snprintf(out, KH_NAME_MAX, "[%s]:%d", host, port);
}

typedef struct {   // a piece of a line (no copy)
    const char *p;
    size_t n;
} span_t;

static int is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

// The next blank-separated field of [*p, end); an empty span at the end.
static span_t next_field(const char **p, const char *end)
{
    const char *s = *p;
    while (s < end && is_blank(*s))
        s++;
    const char *e = s;
    while (e < end && !is_blank(*e))
        e++;
    *p = e;
    return (span_t){s, (size_t)(e - s)};
}

static int span_is(span_t a, const char *s)
{
    return a.n == strlen(s) && memcmp(a.p, s, a.n) == 0;
}

// True when the comma list holds name (case-insensitive, exact).
static int names_match(span_t names, const char *name)
{
    size_t name_n = strlen(name);
    const char *s = names.p, *end = names.p + names.n;
    while (s <= end) {
        const char *comma = memchr(s, ',', (size_t)(end - s));
        const char *e = comma ? comma : end;
        if ((size_t)(e - s) == name_n && strncasecmp(s, name, name_n) == 0)
            return 1;
        if (!comma)
            break;
        s = comma + 1;
    }
    return 0;
}

kh_result_t kh_check(const char *text, const char *host_name, const char *type,
                     const uint8_t *blob, size_t n)
{
    int same_type = 0, other_type = 0;
    static uint8_t key[KH_BLOB_MAX];   // static: too big for a small program stack
    const char *line = text;
    while (*line) {
        const char *nl = strchr(line, '\n');
        const char *end = nl ? nl : line + strlen(line);
        const char *p = line;
        line = nl ? nl + 1 : end;

        span_t names = next_field(&p, end);
        if (names.n == 0 || names.p[0] == '#' || names.p[0] == '@' || names.p[0] == '|')
            continue;
        span_t ktype = next_field(&p, end);
        span_t data = next_field(&p, end);
        if (ktype.n == 0 || data.n == 0 || !names_match(names, host_name))
            continue;
        long key_n = b64_decode(data.p, data.n, key, sizeof key);
        if (key_n < 0)
            continue;   // unparsable: skipped
        if (!span_is(ktype, type)) {
            other_type = 1;
            continue;
        }
        if ((size_t)key_n == n && memcmp(key, blob, n) == 0)
            return KH_OK;
        same_type = 1;
    }
    if (same_type)
        return KH_CHANGED;
    return other_type ? KH_OTHER_TYPES : KH_UNKNOWN;
}

size_t kh_line(const char *host_name, const uint8_t *blob, size_t n, char *out, size_t cap)
{
    static const char type[] = " ssh-ed25519 ";
    size_t name_n = strlen(host_name);
    size_t need = name_n + sizeof type - 1 + B64_LEN(n) + 1;   // + "\n"
    if (need + 1 > cap)
        return 0;
    memcpy(out, host_name, name_n);
    memcpy(out + name_n, type, sizeof type - 1);
    size_t len = name_n + sizeof type - 1;
    len += b64_encode(blob, n, out + len);
    out[len++] = '\n';
    out[len] = '\0';
    return len;
}
