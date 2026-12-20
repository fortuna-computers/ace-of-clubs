// mail_reply: see mail_reply.h.
#include "mail_reply.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "compose.h"
#include "mime.h"

#define LIST_MAX 96     // addresses read from one header, before the limit of the result is checked

typedef struct {
    compose_addr_t v[LIST_MAX];
    size_t n;
} addrs_t;

// Reads header `name` as an address list into a (appended). Names have their RFC 2047 words
// decoded. 0, or -1 with errno (EINVAL: a bad address) and why.
static int read_list(const char *hdrs, size_t hlen, const char *name, addrs_t *a, char *why, size_t wn)
{
    char val[4096];
    if (mime_header_get(hdrs, hlen, name, val, sizeof val) <= 0)
        return 0;
    compose_addr_t tmp[LIST_MAX];
    int n = compose_parse_addrs(val, tmp, LIST_MAX);
    if (n < 0) {
        snprintf(why, wn, errno == E2BIG ? "the %s header lists too many addresses" : "can't read an address in the %s header", name);
        return -1;
    }
    for (int i = 0; i < n && a->n < LIST_MAX; i++) {
        char dec[sizeof tmp[i].name];
        mime_decode_words(tmp[i].name, dec, sizeof dec);
        a->v[a->n] = tmp[i];
        snprintf(a->v[a->n].name, sizeof a->v[a->n].name, "%s", dec);
        a->n++;
    }
    return 0;
}

static bool has(const addrs_t *a, const char *addr)
{
    for (size_t i = 0; i < a->n; i++)
        if (strcasecmp(a->v[i].addr, addr) == 0)
            return true;
    return false;
}

// Adds the entries of src to dst unless dst, `also` or the user's own address has them.
static void merge(addrs_t *dst, const addrs_t *src, const addrs_t *also, const char *own)
{
    for (size_t i = 0; i < src->n && dst->n < LIST_MAX; i++) {
        const char *ad = src->v[i].addr;
        if ((own != NULL && strcasecmp(ad, own) == 0) || has(dst, ad) || (also != NULL && has(also, ad)))
            continue;
        dst->v[dst->n++] = src->v[i];
    }
}

// "Name" <a@b> (the name quoted when it has one), a, b, c.
static int format_list(const addrs_t *a, char *out, size_t n, const char *field, char *why, size_t wn)
{
    if (a->n > REPLY_MAX_ADDRS) {
        snprintf(why, wn, "too many recipients in %s (%zu; the limit is %d)", field, a->n, REPLY_MAX_ADDRS);
        errno = E2BIG;
        return -1;
    }
    size_t o = 0;
    out[0] = '\0';
    for (size_t i = 0; i < a->n; i++) {
        char item[sizeof a->v[i].name * 2 + sizeof a->v[i].addr + 8];
        if (a->v[i].name[0] != '\0') {
            char q[sizeof a->v[i].name * 2];
            size_t k = 0;
            for (const char *p = a->v[i].name; *p != '\0'; p++) {
                if (*p == '"' || *p == '\\')
                    q[k++] = '\\';
                q[k++] = *p;
            }
            q[k] = '\0';
            snprintf(item, sizeof item, "\"%s\" <%s>", q, a->v[i].addr);
        } else {
            snprintf(item, sizeof item, "%s", a->v[i].addr);
        }
        size_t l = strlen(item);
        if (o + l + 3 > n) {
            snprintf(why, wn, "the %s list is too long", field);
            errno = E2BIG;
            return -1;
        }
        o += (size_t)snprintf(out + o, n - o, "%s%s", i > 0 ? ", " : "", item);
    }
    return 0;
}

static bool starts_with_ci(const char *s, const char *prefix)
{
    return strncasecmp(s, prefix, strlen(prefix)) == 0;
}

void reply_subject(const char *hdrs, size_t hlen, bool forward, char *out, size_t n)
{
    char raw[400], dec[400];
    raw[0] = '\0';
    mime_header_get(hdrs, hlen, "Subject", raw, sizeof raw);
    mime_decode_words(raw, dec, sizeof dec);
    const char *s = dec;
    while (*s == ' ')
        s++;
    bool has_prefix = forward ? starts_with_ci(s, "Fwd:") || starts_with_ci(s, "Fw:") : starts_with_ci(s, "Re:");
    snprintf(out, n, "%s%s", has_prefix ? "" : forward ? "Fwd: " : "Re: ", s);
}

int reply_make(const char *hdrs, size_t hlen, const char *own, bool all, reply_t *out, char *why, size_t wn)
{
    memset(out, 0, sizeof *out);
    addrs_t *base = calloc(6, sizeof *base);        // off the stack
    if (base == NULL) {
        snprintf(why, wn, "out of memory");
        errno = ENOMEM;
        return -1;
    }
    addrs_t *from = &base[0], *rto = &base[1], *to = &base[2], *cc = &base[3], *res = &base[4], *ccres = &base[5];
    int rc = -1;
    if (read_list(hdrs, hlen, "From", from, why, wn) < 0 || read_list(hdrs, hlen, "Reply-To", rto, why, wn) < 0)
        goto done;
    if (all && (read_list(hdrs, hlen, "To", to, why, wn) < 0 || read_list(hdrs, hlen, "Cc", cc, why, wn) < 0))
        goto done;
    const addrs_t *first = rto->n > 0 ? rto : from;
    if (first->n == 0) {
        snprintf(why, wn, "the message has no sender to answer");
        errno = EINVAL;
        goto done;
    }
    // A plain Reply answers whoever it names, even the user (a reply to a sent message); a
    // Reply all never writes to the user.
    merge(res, first, NULL, all ? own : NULL);
    if (all) {
        merge(res, to, NULL, own);
        merge(ccres, cc, res, own);               // the original's Cc, minus what To has
        if (res->n == 0 && ccres->n > 0) {        // nobody but the user in To: Cc takes its place
            *res = *ccres;
            ccres->n = 0;
        }
        if (format_list(ccres, out->cc, sizeof out->cc, "Cc", why, wn) < 0)
            goto done;
    }
    if (res->n == 0) {
        snprintf(why, wn, "nobody is left to write to");
        errno = EINVAL;
        goto done;
    }
    if (format_list(res, out->to, sizeof out->to, "To", why, wn) < 0)
        goto done;

    reply_subject(hdrs, hlen, false, out->subject, sizeof out->subject);
    char id[320] = "", refs[900] = "";
    mime_header_get(hdrs, hlen, "Message-ID", id, sizeof id);
    mime_header_get(hdrs, hlen, "References", refs, sizeof refs);
    snprintf(out->in_reply_to, sizeof out->in_reply_to, "%s", id);
    if (id[0] != '\0')
        snprintf(out->references, sizeof out->references, "%s%s%s", refs, refs[0] != '\0' ? " " : "", id);
    else
        snprintf(out->references, sizeof out->references, "%s", refs);

    const compose_addr_t *s = &from->v[0];
    if (from->n == 0)
        s = &rto->v[0];
    snprintf(out->who, sizeof out->who, "%s", s->name[0] != '\0' ? s->name : s->addr);
    char draw[90];
    draw[0] = '\0';
    mime_header_get(hdrs, hlen, "Date", draw, sizeof draw);
    snprintf(out->date, sizeof out->date, "%s", draw);
    rc = 0;
done:
    free(base);
    return rc;
}

// "\n\n-- \n<sig>" (RFC 3676: the delimiter has its trailing space), or "".
static char *sig_block(const char *sig)
{
    size_t n = sig != NULL ? strlen(sig) : 0;
    while (n > 0 && (sig[n - 1] == '\n' || sig[n - 1] == '\r' || sig[n - 1] == ' '))
        n--;
    size_t start = 0;
    while (start < n && (sig[start] == '\n' || sig[start] == '\r'))
        start++;
    if (n == start)
        return strdup("");
    char *b = malloc(n - start + 8);
    if (b == NULL)
        return NULL;
    memcpy(b, "\n\n-- \n", 6);
    memcpy(b + 6, sig + start, n - start);
    b[6 + n - start] = '\0';
    return b;
}

char *reply_new_text(const char *sig)
{
    return sig_block(sig);
}

static char *join(const char *sigblock, const char *tail)
{
    char *t = malloc(strlen(sigblock) + strlen(tail) + 4);
    if (t != NULL)
        sprintf(t, "%s\n\n%s", sigblock, tail);
    return t;
}

char *reply_quote_text(const char *sig, const reply_t *r, const char *body)
{
    char *sb = sig_block(sig);
    char *q = compose_reply_quote(r->date, r->who, body != NULL ? body : "");
    char *t = sb != NULL && q != NULL ? join(sb, q) : NULL;
    free(sb);
    free(q);
    if (t == NULL)
        errno = ENOMEM;
    return t;
}

char *reply_forward_text(const char *sig, const char *hdrs, size_t hlen, const char *body)
{
    char from[300] = "", date[160] = "", subj[400] = "", to[600] = "", raw[600];
    const struct { const char *name; char *out; size_t n; } f[] = {
        { "From", from, sizeof from }, { "Date", date, sizeof date },
        { "Subject", subj, sizeof subj }, { "To", to, sizeof to },
    };
    for (size_t i = 0; i < 4; i++) {
        raw[0] = '\0';
        mime_header_get(hdrs, hlen, f[i].name, raw, sizeof raw);
        mime_decode_words(raw, f[i].out, f[i].n);
    }
    char *sb = sig_block(sig);
    char *fw = compose_forward(from, date, subj, to, body != NULL ? body : "");
    char *t = sb != NULL && fw != NULL ? join(sb, fw) : NULL;
    free(sb);
    free(fw);
    if (t == NULL)
        errno = ENOMEM;
    return t;
}
