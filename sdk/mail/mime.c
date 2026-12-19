// MIME helpers (task 8.18a). See mime.h.
#include "mime.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "b64.h"

// ---- small helpers -------------------------------------------------------

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Appends the UTF-8 of cp at out[*o]; false (nothing written) when it would
// not leave room for the NUL.
static bool put_cp(char *out, size_t size, size_t *o, uint32_t cp)
{
    char b[4];
    size_t n;
    if (cp < 0x80) { b[0] = (char)cp; n = 1; }
    else if (cp < 0x800) { b[0] = (char)(0xC0 | cp >> 6); b[1] = (char)(0x80 | (cp & 63)); n = 2; }
    else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | cp >> 12); b[1] = (char)(0x80 | (cp >> 6 & 63)); b[2] = (char)(0x80 | (cp & 63)); n = 3;
    } else {
        b[0] = (char)(0xF0 | cp >> 18); b[1] = (char)(0x80 | (cp >> 12 & 63));
        b[2] = (char)(0x80 | (cp >> 6 & 63)); b[3] = (char)(0x80 | (cp & 63)); n = 4;
    }
    if (*o + n + 1 > size)
        return false;
    memcpy(out + *o, b, n);
    *o += n;
    return true;
}

static bool put_byte(char *out, size_t size, size_t *o, char c)
{
    if (*o + 2 > size)
        return false;
    out[(*o)++] = c;
    return true;
}

// ---- header lookup -------------------------------------------------------

long mime_header_get(const char *hdrs, size_t len, const char *name, char *out, size_t size)
{
    if (size == 0)
        return -1;
    size_t nlen = strlen(name);
    size_t p = 0;
    while (p < len) {
        size_t e = p;
        while (e < len && hdrs[e] != '\n')
            e++;
        size_t le = e;                          // line end without CR
        if (le > p && hdrs[le - 1] == '\r')
            le--;
        if (le == p)
            return -1;                          // empty line: end of the headers
        if (le - p > nlen && hdrs[p + nlen] == ':' && strncasecmp(hdrs + p, name, nlen) == 0) {
            size_t o = 0;
            size_t q = p + nlen + 1;
            for (;;) {
                while (q < le && is_blank(hdrs[q]))
                    q++;
                if (o > 0 && q < le && o + 1 < size)
                    out[o++] = ' ';
                for (; q < le && o + 1 < size; q++)
                    out[o++] = hdrs[q];
                // continuation line?
                size_t np = e < len ? e + 1 : len;
                if (np >= len || !is_blank(hdrs[np]))
                    break;
                e = np;
                while (e < len && hdrs[e] != '\n')
                    e++;
                le = e;
                if (le > np && hdrs[le - 1] == '\r')
                    le--;
                q = np;
            }
            while (o > 0 && is_blank(out[o - 1]))
                o--;
            out[o] = '\0';
            return (long)o;
        }
        p = e + 1;
    }
    return -1;
}

// ---- quoted-printable ----------------------------------------------------

// Core of QP and of the RFC 2047 "Q" encoding (q: `_` is a space, no soft breaks).
static size_t qp_core(const char *in, size_t len, uint8_t *out, size_t size, bool q, size_t *used)
{
    size_t i = 0, o = 0;
    while (i < len && o < size) {
        char c = in[i];
        if (q && c == '_') { out[o++] = ' '; i++; continue; }
        if (c != '=') { out[o++] = (uint8_t)c; i++; continue; }
        if (i + 1 >= len)
            break;                              // lone `=` at the end: wait for more
        if (!q && in[i + 1] == '\n') { i += 2; continue; }
        if (!q && in[i + 1] == '\r') {
            if (i + 2 >= len)
                break;
            i += in[i + 2] == '\n' ? 3 : 2;
            continue;
        }
        if (i + 2 >= len && hexval(in[i + 1]) >= 0)
            break;                              // `=X` at the end
        int h = hexval(in[i + 1]), l = i + 2 < len ? hexval(in[i + 2]) : -1;
        if (h >= 0 && l >= 0) {
            out[o++] = (uint8_t)(h << 4 | l);
            i += 3;
        } else {
            out[o++] = '=';
            i++;
        }
    }
    if (used)
        *used = i;
    return o;
}

size_t mime_qp_decode(const char *in, size_t len, uint8_t *out, size_t size, size_t *used)
{
    return qp_core(in, len, out, size, false, used);
}

// ---- base64 --------------------------------------------------------------

void mime_b64_init(mime_b64_t *st)
{
    st->n = 0;
    st->done = false;
}

long mime_b64_feed(mime_b64_t *st, const char *in, size_t len, uint8_t *out, size_t size)
{
    size_t o = 0;
    for (size_t i = 0; i < len && !st->done; i++) {
        char c = in[i];
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t')
            continue;
        st->group[st->n++] = c;
        if (st->n < 4)
            continue;
        st->n = 0;
        uint8_t tmp[3];
        long n = b64_decode(st->group, 4, tmp, sizeof tmp);
        if (n < 0 || o + (size_t)n > size)
            return -1;
        memcpy(out + o, tmp, (size_t)n);
        o += (size_t)n;
        if (st->group[3] == '=')
            st->done = true;
    }
    return (long)o;
}

long mime_b64_decode(const char *in, size_t len, uint8_t *out, size_t size)
{
    mime_b64_t st;
    mime_b64_init(&st);
    long n = mime_b64_feed(&st, in, len, out, size);
    if (n < 0 || (st.n != 0 && !st.done))
        return -1;
    return n;
}

// ---- charsets ------------------------------------------------------------

enum { CS_UTF8, CS_LATIN1, CS_LATIN9, CS_CP1252 };

static int charset_id(const char *cs)
{
    static const struct { const char *name; int id; } names[] = {
        {"utf-8", CS_UTF8}, {"utf8", CS_UTF8}, {"us-ascii", CS_UTF8}, {"ascii", CS_UTF8},
        {"iso-8859-1", CS_LATIN1}, {"iso8859-1", CS_LATIN1}, {"latin1", CS_LATIN1}, {"l1", CS_LATIN1},
        {"iso-8859-15", CS_LATIN9}, {"latin9", CS_LATIN9},
        {"windows-1252", CS_CP1252}, {"cp1252", CS_CP1252},
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (strcasecmp(cs, names[i].name) == 0)
            return names[i].id;
    return -1;
}

// U+0080..U+009F of Windows-1252 (copy of sdk/ui/md/html_tok.c's table: that
// one is private to the HTML tokenizer; merge them if a third user shows up).
static const uint16_t cp1252[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

static uint32_t latin9_cp(uint8_t b)
{
    switch (b) {
    case 0xA4: return 0x20AC;
    case 0xA6: return 0x160;
    case 0xA8: return 0x161;
    case 0xB4: return 0x17D;
    case 0xB8: return 0x17E;
    case 0xBC: return 0x152;
    case 0xBD: return 0x153;
    case 0xBE: return 0x178;
    default: return b;
    }
}

// The length of the valid UTF-8 sequence at s (0 when invalid).
static size_t utf8_seq(const uint8_t *s, size_t n)
{
    size_t need = s[0] >= 0xC2 && s[0] <= 0xDF ? 1 : (s[0] & 0xF0) == 0xE0 ? 2 : s[0] >= 0xF0 && s[0] <= 0xF4 ? 3 : 0;
    if (need == 0 || need >= n)
        return 0;
    for (size_t k = 1; k <= need; k++)
        if ((s[k] & 0xC0) != 0x80)
            return 0;
    return need + 1;
}

long mime_to_utf8(const char *charset, const char *in, size_t len, char *out, size_t size)
{
    int id = charset ? charset_id(charset) : -1;
    if (id < 0)
        return -1;
    if (size == 0)
        return 0;
    const uint8_t *s = (const uint8_t *)in;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = s[i];
        if (b < 0x80) {
            if (!put_byte(out, size, &o, (char)b)) break;
        } else if (id == CS_UTF8) {
            size_t n = utf8_seq(s + i, len - i);
            if (n == 0) {
                if (!put_byte(out, size, &o, '?')) break;
            } else {
                if (o + n + 1 > size) break;
                memcpy(out + o, s + i, n);
                o += n;
                i += n - 1;
            }
        } else {
            uint32_t cp = id == CS_LATIN9 ? latin9_cp(b) : id == CS_CP1252 && b < 0xA0 ? cp1252[b - 0x80] : b;
            if (!put_cp(out, size, &o, cp)) break;
        }
    }
    out[o] = '\0';
    return (long)o;
}

// ---- RFC 2047 words ------------------------------------------------------

#define WORD_MAX 200                            // longest encoded text we decode

// Decodes the encoded word at in (which starts with `=?`) into out; *next is
// the first byte after it. Returns the bytes written, or -1 if it is not a
// word we can decode.
static long decode_word(const char *in, char *out, size_t size, const char **next)
{
    const char *cs = in + 2;
    const char *q1 = strchr(cs, '?');
    if (!q1 || q1 == cs || q1 - cs >= 40)
        return -1;
    char enc = q1[1];
    if (q1[2] != '?' || (enc != 'B' && enc != 'b' && enc != 'Q' && enc != 'q'))
        return -1;
    const char *text = q1 + 3;
    const char *end = text;
    while (*end && *end != '?' && !isspace((unsigned char)*end))
        end++;
    if (end[0] != '?' || end[1] != '=' || (size_t)(end - text) > WORD_MAX)
        return -1;
    char charset[40];
    size_t cn = (size_t)(q1 - cs);
    memcpy(charset, cs, cn);
    charset[cn] = '\0';
    char *lang = strchr(charset, '*');          // RFC 2231 language suffix
    if (lang)
        *lang = '\0';
    uint8_t raw[WORD_MAX];
    long n;
    if (enc == 'B' || enc == 'b') {
        n = b64_decode(text, (size_t)(end - text), raw, sizeof raw);
    } else {
        size_t used;
        n = (long)qp_core(text, (size_t)(end - text), raw, sizeof raw, true, &used);
        if (used != (size_t)(end - text))
            n = -1;
    }
    if (n < 0)
        return -1;
    long w = mime_to_utf8(charset, (const char *)raw, (size_t)n, out, size);
    if (w < 0)
        return -1;
    *next = end + 2;
    return w;
}

size_t mime_decode_words(const char *in, char *out, size_t size)
{
    if (size == 0)
        return 0;
    size_t o = 0;
    bool prev_word = false;
    const char *p = in;
    while (*p) {
        if (isspace((unsigned char)*p) && prev_word) {
            const char *q = p;
            while (isspace((unsigned char)*q))
                q++;
            char tmp[1];
            const char *nx;
            // A word follows the blanks: they are dropped. (A 1-byte buffer
            // only checks that the word decodes.)
            if (q[0] == '=' && q[1] == '?' && decode_word(q, tmp, 1, &nx) >= 0) {
                p = q;
                continue;
            }
        }
        if (p[0] == '=' && p[1] == '?') {
            const char *nx;
            long w = decode_word(p, out + o, size - o, &nx);
            if (w >= 0) {
                o += (size_t)w;
                p = nx;
                prev_word = true;
                continue;
            }
        }
        if (!put_byte(out, size, &o, *p))
            break;
        p++;
        prev_word = false;
    }
    out[o] = '\0';
    return o;
}

// ---- Content-Type parameters ---------------------------------------------

#define PARAM_MAX 512

// Appends a parameter segment: pct-decoded when `ext`, else as it is.
static void seg_append(char *buf, size_t *o, const char *s, size_t n, bool ext)
{
    for (size_t i = 0; i < n && *o + 1 < PARAM_MAX; i++) {
        if (ext && s[i] == '%' && i + 2 < n && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            buf[(*o)++] = (char)(hexval(s[i + 1]) << 4 | hexval(s[i + 2]));
            i += 2;
        } else {
            buf[(*o)++] = s[i];
        }
    }
}

long mime_param(const char *value, const char *name, char *out, size_t size)
{
    if (size == 0)
        return -1;
    size_t nlen = strlen(name);
    char buf[PARAM_MAX];
    size_t o = 0;
    bool found = false, extended = false;
    char charset[40] = "";
    // Skip the main value (up to the first `;` outside quotes).
    const char *p = value;
    bool inq = false;
    while (*p && (inq || *p != ';')) {
        if (*p == '"') inq = !inq;
        p++;
    }
    while (*p == ';') {
        p++;
        while (isspace((unsigned char)*p))
            p++;
        const char *k = p;
        while (*p && *p != '=' && *p != ';' && !isspace((unsigned char)*p))
            p++;
        size_t klen = (size_t)(p - k);
        while (isspace((unsigned char)*p))
            p++;
        if (*p != '=')
            continue;
        p++;
        while (isspace((unsigned char)*p))
            p++;
        char val[PARAM_MAX];
        size_t vn = 0;
        if (*p == '"') {
            p++;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1])
                    p++;
                if (vn + 1 < sizeof val)
                    val[vn++] = *p;
                p++;
            }
            if (*p == '"')
                p++;
        } else {
            while (*p && *p != ';' && !isspace((unsigned char)*p)) {
                if (vn + 1 < sizeof val)
                    val[vn++] = *p;
                p++;
            }
        }
        val[vn] = '\0';
        while (*p && *p != ';')
            p++;
        // Does the key name our parameter? name, name*, name*N, name*N*
        if (klen < nlen || strncasecmp(k, name, nlen) != 0)
            continue;
        const char *r = k + nlen, *kend = k + klen;
        bool star_end = false;
        if (r < kend && *r == '*') {
            r++;
            while (r < kend && isdigit((unsigned char)*r))
                r++;
            if (r < kend && *r == '*') { star_end = true; r++; }
            else if (r == k + nlen + 1) star_end = true;    // `name*` with no number
        }
        if (r != kend)
            continue;
        bool numbered = (size_t)(kend - k) > nlen + 1 && k[nlen] == '*' && isdigit((unsigned char)k[nlen + 1]);
        bool first = !numbered || k[nlen + 1] == '0';
        const char *v = val;
        size_t n = vn;
        if (star_end && first) {                // charset'lang'text
            const char *a = memchr(v, '\'', n);
            const char *b = a ? memchr(a + 1, '\'', n - (size_t)(a + 1 - v)) : NULL;
            if (b) {
                size_t cl = (size_t)(a - v);
                if (cl >= sizeof charset) cl = sizeof charset - 1;
                memcpy(charset, v, cl);
                charset[cl] = '\0';
                n -= (size_t)(b + 1 - v);
                v = b + 1;
            }
        }
        if (!numbered && (found && extended) && !star_end)
            continue;                           // name*= wins over name=
        if (!numbered) {
            o = 0;
            extended = star_end;
        } else if (star_end) {
            extended = true;
        }
        found = true;
        seg_append(buf, &o, v, n, star_end);
    }
    if (!found)
        return -1;
    buf[o] = '\0';
    char *src = buf;
    char conv[PARAM_MAX * 2];
    if (extended && charset[0] && mime_to_utf8(charset, buf, o, conv, sizeof conv) >= 0)
        src = conv;
    return (long)mime_decode_words(src, out, size);
}

// ---- HTML to text --------------------------------------------------------

static const struct { const char *name; uint32_t cp; } entities[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", ' '},
    {"copy", 0xA9}, {"reg", 0xAE}, {"hellip", 0x2026}, {"mdash", 0x2014}, {"ndash", 0x2013},
    {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
    {"euro", 0x20AC}, {"bull", 0x2022}, {"middot", 0xB7}, {"laquo", 0xAB}, {"raquo", 0xBB},
};

// The entity at s (`&...;`, len bytes left): the code point and its length, or 0.
static size_t entity_at(const char *s, size_t len, uint32_t *cp)
{
    size_t e = 1;
    while (e < len && e < 12 && s[e] != ';' && (isalnum((unsigned char)s[e]) || s[e] == '#'))
        e++;
    if (e >= len || s[e] != ';' || e == 1)
        return 0;
    if (s[1] == '#') {
        char *end;
        char num[12];
        memcpy(num, s + 2, e - 2);
        num[e - 2] = '\0';
        unsigned long v = (num[0] == 'x' || num[0] == 'X') ? strtoul(num + 1, &end, 16) : strtoul(num, &end, 10);
        if (*end || num[0] == '\0' || v == 0 || v > 0x10FFFF || (v >= 0xD800 && v < 0xE000))
            return 0;
        *cp = v == 0xA0 ? ' ' : (uint32_t)v;
        return e + 1;
    }
    for (size_t i = 0; i < sizeof entities / sizeof *entities; i++)
        if (strlen(entities[i].name) == e - 1 && memcmp(entities[i].name, s + 1, e - 1) == 0) {
            *cp = entities[i].cp;
            return e + 1;
        }
    return 0;
}

static bool tag_is(const char *name, size_t n, const char *want)
{
    return strlen(want) == n && strncasecmp(name, want, n) == 0;
}

static bool is_block_tag(const char *name, size_t n)
{
    static const char *const blocks[] = {"br", "p", "div", "li", "tr", "ul", "ol", "table", "blockquote",
                                         "h1", "h2", "h3", "h4", "h5", "h6", "hr", "pre"};
    for (size_t i = 0; i < sizeof blocks / sizeof *blocks; i++)
        if (tag_is(name, n, blocks[i]))
            return true;
    return false;
}

size_t mime_strip_html(const char *in, size_t len, char *out, size_t size)
{
    if (size == 0)
        return 0;
    size_t o = 0, i = 0;
    bool space = false;                         // a blank is owed before the next text
    int nl = 2;                                 // line breaks at the end of out (2: start of text)
    while (i < len) {
        char c = in[i];
        if (c == '<') {
            if (len - i >= 4 && memcmp(in + i, "<!--", 4) == 0) {
                const char *e = NULL;
                for (size_t k = i + 4; k + 2 < len; k++)
                    if (in[k] == '-' && in[k + 1] == '-' && in[k + 2] == '>') { e = in + k + 3; break; }
                i = e ? (size_t)(e - in) : len;
                continue;
            }
            size_t j = i + 1;
            bool closing = j < len && in[j] == '/';
            if (closing)
                j++;
            size_t ns = j;
            while (j < len && isalnum((unsigned char)in[j]))
                j++;
            size_t nn = j - ns;
            if (nn == 0 && !(j < len && (in[j] == '!' || in[j] == '?'))) {   // a `<` that is text
                if (space && nl == 0 && o + 2 <= size)
                    out[o++] = ' ';
                space = false;
                if (!put_byte(out, size, &o, '<')) break;
                nl = 0;
                i++;
                continue;
            }
            while (j < len && in[j] != '>') {   // to the end of the tag, over quoted values
                if (in[j] == '"' || in[j] == '\'') {
                    char qc = in[j++];
                    while (j < len && in[j] != qc)
                        j++;
                }
                if (j < len)
                    j++;
            }
            i = j < len ? j + 1 : len;
            if (!closing && (tag_is(in + ns, nn, "script") || tag_is(in + ns, nn, "style"))) {
                const char *want = tag_is(in + ns, nn, "script") ? "</script" : "</style";
                size_t wl = strlen(want);
                while (i < len && !(in[i] == '<' && len - i >= wl && strncasecmp(in + i, want, wl) == 0))
                    i++;
                while (i < len && in[i] != '>')
                    i++;
                i = i < len ? i + 1 : len;
            } else if (nn > 0 && is_block_tag(in + ns, nn)) {
                int want = (tag_is(in + ns, nn, "p") || tag_is(in + ns, nn, "div") || (nn == 2 && in[ns] == 'h')) && closing ? 2 : 1;
                while (nl < want && o + 2 <= size) {
                    out[o++] = '\n';
                    nl++;
                }
                space = false;
            }
            continue;
        }
        if (isspace((unsigned char)c)) {
            space = true;
            i++;
            continue;
        }
        uint32_t cp = 0;
        size_t el = c == '&' ? entity_at(in + i, len - i, &cp) : 0;
        if (el && cp == ' ') {                  // &nbsp; is a blank
            space = true;
            i += el;
            continue;
        }
        if (space && nl == 0 && o + 2 <= size)
            out[o++] = ' ';
        space = false;
        if (el) {
            if (!put_cp(out, size, &o, cp)) break;
            i += el;
        } else {
            if (!put_byte(out, size, &o, c)) break;
            i++;
        }
        nl = 0;
    }
    while (o > 0 && (out[o - 1] == '\n' || out[o - 1] == ' '))
        o--;
    out[o] = '\0';
    return o;
}
