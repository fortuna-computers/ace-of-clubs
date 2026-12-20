#include "sshd_keys.h"

#include <string.h>

#include "b64.h"

static int is_blank(char c) { return c == ' ' || c == '\t'; }

// A line whose first word is a known key type is a key; anything else starts with options.
static int is_key_type(const char *w, size_t n)
{
    static const char *const types[] = { "ssh-ed25519", "ssh-rsa", "ssh-dss", "ecdsa-sha2-nistp256",
                                         "ecdsa-sha2-nistp384", "ecdsa-sha2-nistp521",
                                         "sk-ssh-ed25519@openssh.com", "sk-ecdsa-sha2-nistp256@openssh.com" };
    for (size_t i = 0; i < sizeof types / sizeof types[0]; i++)
        if (strlen(types[i]) == n && memcmp(types[i], w, n) == 0)
            return 1;
    return 0;
}

int ak_find(const char *text, size_t len, const uint8_t *blob, size_t blob_len,
            char *comment, size_t cap, int *skipped_options)
{
    if (skipped_options)
        *skipped_options = 0;
    if (comment && cap)
        comment[0] = '\0';
    size_t pos = 0;
    while (pos < len) {
        size_t end = pos;
        while (end < len && text[end] != '\n')
            end++;
        const char *l = text + pos;
        size_t n = end - pos;
        pos = end + 1;
        while (n > 0 && (l[n - 1] == '\r' || is_blank(l[n - 1])))
            n--;
        while (n > 0 && is_blank(*l)) {
            l++;
            n--;
        }
        if (n == 0 || l[0] == '#')
            continue;
        size_t w1 = 0;
        while (w1 < n && !is_blank(l[w1]))
            w1++;
        if (!is_key_type(l, w1)) {
            if (skipped_options)
                (*skipped_options)++;
            continue;
        }
        if (w1 != 11 || memcmp(l, "ssh-ed25519", 11) != 0)
            continue;
        size_t b = w1;
        while (b < n && is_blank(l[b]))
            b++;
        size_t e = b;
        while (e < n && !is_blank(l[e]))
            e++;
        uint8_t dec[128];
        long d = b64_decode(l + b, e - b, dec, sizeof dec);
        if (d < 0 || (size_t)d != blob_len || memcmp(dec, blob, blob_len) != 0)
            continue;
        if (comment && cap) {
            while (e < n && is_blank(l[e]))
                e++;
            size_t c = n - e;
            if (c > cap - 1)
                c = cap - 1;
            memcpy(comment, l + e, c);
            comment[c] = '\0';
        }
        return 1;
    }
    return 0;
}
