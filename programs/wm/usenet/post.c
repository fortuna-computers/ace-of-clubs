// post: see post.h.
#include "post.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "compose.h"
#include "mail_reply.h"
#include "mime.h"

static void fail(char *why, size_t n, int err, const char *text)
{
    snprintf(why, n, "%s", text);
    errno = err;
}

// Copies s without blanks, to the NUL-terminated out. false: it does not fit.
static bool squeeze(const char *s, char *out, size_t size)
{
    size_t o = 0;
    for (; *s != '\0'; s++) {
        if (*s == ' ' || *s == '\t')
            continue;
        if (o + 1 >= size)
            return false;
        out[o++] = *s;
    }
    out[o] = '\0';
    return true;
}

#define MAX_IDS 256

// References + the Message-ID, as a string of ids, trimmed.
static void make_refs(const char *refs, const char *id, char *out, size_t size)
{
    const char *ids[MAX_IDS];
    size_t lens[MAX_IDS], n = 0, total = 0;
    const char *srcs[2] = { refs, id };
    for (int k = 0; k < 2; k++) {
        const char *s = srcs[k];
        while ((s = strchr(s, '<')) != NULL) {
            const char *e = strchr(s, '>');
            if (e == NULL)
                break;
            if (n == MAX_IDS) {                     // drop the second oldest to make room
                total -= lens[1] + 1;
                memmove(&ids[1], &ids[2], (n - 2) * sizeof ids[0]);
                memmove(&lens[1], &lens[2], (n - 2) * sizeof lens[0]);
                n--;
            }
            ids[n] = s;
            lens[n] = (size_t)(e - s) + 1;
            total += lens[n] + 1;
            n++;
            s = e + 1;
        }
    }
    while (n > 2 && total - 1 > POST_REFS_MAX) {
        total -= lens[1] + 1;
        memmove(&ids[1], &ids[2], (n - 2) * sizeof ids[0]);
        memmove(&lens[1], &lens[2], (n - 2) * sizeof lens[0]);
        n--;
    }
    size_t o = 0;
    for (size_t i = 0; i < n && o + lens[i] + 2 < size; i++) {
        if (i > 0)
            out[o++] = ' ';
        memcpy(out + o, ids[i], lens[i]);
        o += lens[i];
    }
    out[o] = '\0';
}

int post_followup(const char *hdrs, size_t hlen, followup_t *out, char *why, size_t wn)
{
    memset(out, 0, sizeof *out);
    char raw[1024];
    raw[0] = '\0';
    if (mime_header_get(hdrs, hlen, "Followup-To", raw, sizeof raw) <= 0)
        mime_header_get(hdrs, hlen, "Newsgroups", raw, sizeof raw);
    if (strcasecmp(raw, "poster") == 0) {
        fail(why, wn, EPERM, "the author asked for answers by e-mail (Followup-To: poster)");
        return -1;
    }
    if (raw[0] == '\0') {
        fail(why, wn, EINVAL, "the article names no newsgroup to answer in");
        return -1;
    }
    if (!squeeze(raw, out->groups, sizeof out->groups)) {
        fail(why, wn, EINVAL, "the article's newsgroup list is too long");
        return -1;
    }
    reply_subject(hdrs, hlen, false, out->subject, sizeof out->subject);
    char refs[4096], id[320];   // the tail of a long References is the part that matters
    refs[0] = id[0] = '\0';
    mime_header_get(hdrs, hlen, "References", refs, sizeof refs);
    mime_header_get(hdrs, hlen, "Message-ID", id, sizeof id);
    make_refs(refs, id, out->references, sizeof out->references);
    return 0;
}

// "\n-- \n<sig>\n" for a signature with text, else "".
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
    memcpy(b, "-- \n", 4);
    memcpy(b + 4, sig + start, n - start);
    memcpy(b + 4 + n - start, "\n", 2);
    return b;
}

char *post_new_text(const char *sig)
{
    char *sb = sig_block(sig);
    if (sb == NULL || sb[0] == '\0')
        return sb != NULL ? sb : (errno = ENOMEM, NULL);
    char *t = malloc(strlen(sb) + 3);
    if (t != NULL)
        sprintf(t, "\n\n%s", sb);
    else
        errno = ENOMEM;
    free(sb);
    return t;
}

char *post_quote_text(const char *sig, const char *hdrs, size_t hlen, const char *body)
{
    char from[600], dec[600], date[120], who[640];
    from[0] = date[0] = '\0';
    mime_header_get(hdrs, hlen, "From", from, sizeof from);
    mime_header_get(hdrs, hlen, "Date", date, sizeof date);
    mime_decode_words(from, dec, sizeof dec);
    compose_addr_t a;
    snprintf(who, sizeof who, "%s", dec[0] != '\0' ? dec : "someone");
    if (compose_parse_addrs(dec, &a, 1) == 1)
        snprintf(who, sizeof who, "%s", a.name[0] != '\0' ? a.name : a.addr);
    char *q = compose_reply_quote(date, who, body != NULL ? body : "");
    char *sb = sig_block(sig);
    char *t = NULL;
    if (q != NULL && sb != NULL) {
        t = malloc(strlen(q) + strlen(sb) + 4);
        if (t != NULL)
            sprintf(t, "%s\n%s%s", q, sb[0] != '\0' ? "\n" : "", sb);
    }
    free(q);
    free(sb);
    if (t == NULL)
        errno = ENOMEM;
    return t;
}
