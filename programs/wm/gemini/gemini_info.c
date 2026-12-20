// gemini_info.c: see gemini_info.h.
#include "gemini_info.h"

#include <stdio.h>
#include <string.h>

void gemini_fingerprint_hex(const uint8_t fp[32], char *out, size_t size)
{
    size_t n = 0;
    for (int i = 0; i < 32 && n + 3 <= size; i++) {
        n += (size_t)snprintf(out + n, size - n, "%02x", fp[i]);
        if (i % 2 == 1 && i < 31 && n + 2 <= size)
            out[n++] = ' ';
    }
    if (size > 0)
        out[n < size ? n : size - 1] = '\0';
}

static const char *trust_text(gi_trust t)
{
    switch (t) {
    case GI_FIRST_SEEN: return "first seen (saved now)";
    case GI_KNOWN: return "known (matches the saved one)";
    case GI_CHANGED_ACCEPTED: return "changed, accepted";
    case GI_REPLACED: return "replaced an expired one";
    case GI_CHANGED_REFUSED: return "changed, not trusted (page not loaded)";
    }
    return "?";
}

size_t gemini_info_text(const gemini_pageinfo_t *i, const char *url, char *out, size_t size)
{
    char fp[80];
    gemini_fingerprint_hex(i->fingerprint, fp, sizeof fp);
    char fp2[40];   // the second half of the groups goes on its own line
    snprintf(fp2, sizeof fp2, "%s", fp + 40);
    fp[39] = '\0';
    return (size_t)snprintf(out, size,
                            "URL: %s\nStatus: %d %s\nTLS: %s, %s\nSubject: %s\nFingerprint (SHA-256):\n%s\n%s\nTrust: %s",
                            url, i->status, i->meta, i->version, i->cipher,
                            i->subject[0] != '\0' ? i->subject : "(none)", fp, fp2, trust_text(i->trust));
}
