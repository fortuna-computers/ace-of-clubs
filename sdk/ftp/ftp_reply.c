// FTP replies (see ftp_reply.h).
#include "ftp_reply.h"

#include <ctype.h>
#include <errno.h>
#include <string.h>
#include <strings.h>

void ftp_reply_init(ftp_reply *r)
{
    memset(r, 0, sizeof *r);
}

static void add_text(ftp_reply *r, const char *s, size_t n)
{
    // Lines are joined by '\n'; what does not fit is dropped.
    if (r->text_len > 0 || r->multi > 0) {
        if (r->text_len + 1 < FTP_REPLY_MAX) r->text[r->text_len++] = '\n';
    }
    if (n > FTP_REPLY_MAX - 1 - r->text_len) n = FTP_REPLY_MAX - 1 - r->text_len;
    memcpy(r->text + r->text_len, s, n);
    r->text_len += n;
    r->text[r->text_len] = 0;
}

static bool three_digits(const char *s, size_t n, int *code)
{
    if (n < 3 || !isdigit((unsigned char)s[0]) || !isdigit((unsigned char)s[1]) ||
        !isdigit((unsigned char)s[2]))
        return false;
    *code = (s[0] - '0') * 100 + (s[1] - '0') * 10 + (s[2] - '0');
    return true;
}

// One whole line (no CR LF). 1 = the reply is complete, 0 = more lines, -1 = EPROTO.
static int take_line(ftp_reply *r, const char *s, size_t n)
{
    int code;
    bool has = three_digits(s, n, &code);
    if (r->multi == 0) {
        if (!has || code < 100 || code > 599 || (n > 3 && s[3] != ' ' && s[3] != '-')) {
            errno = EPROTO;
            return -1;
        }
        r->code = code;
        r->text_len = 0;
        r->text[0] = 0;
        size_t skip = n > 3 ? 4 : 3;
        add_text(r, s + skip, n - skip);
        if (n > 3 && s[3] == '-') {
            r->multi = code;
            return 0;
        }
        return 1;
    }
    if (has && code == r->multi && (n == 3 || s[3] == ' ')) {
        size_t skip = n > 3 ? 4 : 3;
        add_text(r, s + skip, n - skip);
        r->multi = 0;
        return 1;
    }
    // An inner line: its own text, whatever it starts with ("123-" of the same code dropped).
    if (has && code == r->multi && s[3] == '-') { s += 4; n -= 4; }
    add_text(r, s, n);
    return 0;
}

int ftp_reply_feed(ftp_reply *r, const char *buf, size_t len, bool *done)
{
    *done = false;
    if (r->finished) {
        // The caller took the last reply: start the next one.
        r->finished = false;
        r->line_len = 0;
        r->text_len = 0;
        r->text[0] = 0;
    }
    for (size_t i = 0; i < len; i++) {
        char c = buf[i];
        if (c != '\n') {
            if (r->line_len < sizeof r->line) r->line[r->line_len++] = c;   // longer lines are cut
            continue;
        }
        size_t n = r->line_len;
        r->line_len = 0;
        if (n > 0 && r->line[n - 1] == '\r') n--;
        int rc = take_line(r, r->line, n);
        if (rc < 0) { r->multi = 0; return -1; }
        if (rc == 1) {
            r->finished = true;
            *done = true;
            return (int)i + 1;
        }
    }
    return (int)len;
}

int ftp_parse_epsv(const char *text)
{
    const char *p = strchr(text, '(');
    if (!p || !p[1] || p[1] != p[2] || p[1] != p[3] || isdigit((unsigned char)p[1])) goto bad;
    char d = p[1];
    p += 4;
    long v = 0;
    int digits = 0;
    while (isdigit((unsigned char)*p)) {
        v = v * 10 + (*p++ - '0');
        if (++digits > 5) goto bad;
    }
    if (digits == 0 || *p != d || v < 1 || v > 65535) goto bad;
    return (int)v;
bad:
    errno = EPROTO;
    return -1;
}

int ftp_parse_pasv(const char *text)
{
    // The first number that is followed by a comma starts the six; the text in front may hold
    // the reply code, parentheses or '=' (some servers).
    const char *p = text;
    for (;; p++) {
        if (!*p) goto bad;
        if (!isdigit((unsigned char)*p)) continue;
        const char *q = p;
        while (isdigit((unsigned char)*q)) q++;
        if (*q == ',') break;
        p = q - 1;
    }
    int n[6];
    for (int i = 0; i < 6; i++) {
        if (!isdigit((unsigned char)*p)) goto bad;
        int v = 0;
        while (isdigit((unsigned char)*p)) {
            v = v * 10 + (*p++ - '0');
            if (v > 255) goto bad;
        }
        n[i] = v;
        if (i < 5) {
            if (*p != ',') goto bad;
            p++;
        }
    }
    int port = n[4] * 256 + n[5];
    if (port == 0) goto bad;
    return port;
bad:
    errno = EPROTO;
    return -1;
}

// True when the line, without its leading blanks, starts with word (case-insensitive)
// followed by a blank or the end.
static bool line_is(const char *s, size_t n, const char *word)
{
    while (n > 0 && (*s == ' ' || *s == '\t')) { s++; n--; }
    size_t w = strlen(word);
    return n >= w && strncasecmp(s, word, w) == 0 && (n == w || s[w] == ' ' || s[w] == '\t');
}

unsigned ftp_parse_feat(const char *text)
{
    unsigned flags = 0;
    while (*text) {
        const char *nl = strchr(text, '\n');
        size_t n = nl ? (size_t)(nl - text) : strlen(text);
        if (line_is(text, n, "MLST") || line_is(text, n, "MLSD")) flags |= FTP_FEAT_MLSD;
        if (line_is(text, n, "UTF8")) flags |= FTP_FEAT_UTF8;
        if (line_is(text, n, "SIZE")) flags |= FTP_FEAT_SIZE;
        if (line_is(text, n, "EPSV")) flags |= FTP_FEAT_EPSV;
        text += n + (nl ? 1 : 0);
    }
    return flags;
}
