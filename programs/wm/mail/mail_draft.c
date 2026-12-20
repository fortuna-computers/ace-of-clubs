// mail_draft: see mail_draft.h.
#include "mail_draft.h"

#include <stdio.h>
#include <string.h>

#include "mime.h"

static void get(const char *hdrs, size_t hlen, const char *name, char *out, size_t n)
{
    out[0] = '\0';
    mime_header_get(hdrs, hlen, name, out, n);
}

static void get_decoded(const char *hdrs, size_t hlen, const char *name, char *out, size_t n)
{
    char raw[4096];
    get(hdrs, hlen, name, raw, sizeof raw);
    mime_decode_words(raw, out, n);
}

void draft_read(const char *hdrs, size_t hlen, draft_fields_t *out)
{
    memset(out, 0, sizeof *out);
    get_decoded(hdrs, hlen, "To", out->to, sizeof out->to);
    get_decoded(hdrs, hlen, "Cc", out->cc, sizeof out->cc);
    get_decoded(hdrs, hlen, "Subject", out->subject, sizeof out->subject);
    get(hdrs, hlen, "In-Reply-To", out->in_reply_to, sizeof out->in_reply_to);
    get(hdrs, hlen, "References", out->references, sizeof out->references);
    get(hdrs, hlen, "Message-ID", out->message_id, sizeof out->message_id);
}

bool draft_needs_search(uint32_t newuid)
{
    return newuid == 0;
}

size_t draft_stale(uint32_t prev, uint32_t newuid, const uint32_t *found, size_t nfound, uint32_t *out, size_t max)
{
    size_t n = 0;
    if (newuid != 0) {
        if (prev != 0 && prev != newuid && max > 0)
            out[n++] = prev;
        return n;
    }
    uint32_t top = 0;
    for (size_t i = 0; i < nfound; i++)
        if (found[i] > top)
            top = found[i];
    for (size_t i = 0; i < nfound && n < max; i++)
        if (found[i] != top)
            out[n++] = found[i];
    return n;
}

void draft_new_id(unsigned n, long now, char *out, size_t size)
{
    snprintf(out, size, "<draft.%u.%ld@ace>", n, now);
}
