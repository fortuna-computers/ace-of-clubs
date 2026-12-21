// The streaming HTML tokenizer (task 14.3d). Interface and rules: html_tok.h.
// Pure: no drawing, no I/O. The input goes charset decoder -> byte state
// machine; text is kept raw and its entities are decoded when a tag or the end
// ends it, so the tokens do not depend on how the input was split.
#include "html_tok.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

enum { S_DATA, S_LT, S_END_LT, S_TAG, S_BANG, S_COMMENT, S_BOGUS, S_RAW, S_SKIP_GT };

#define MAX_TAG (64 * 1024)         // longer tags lose their tail (a data: URL, say)
#define SKIP_KEEP 4096              // script/style: the text is dropped past this

// ---- charsets and entities ----

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static bool is_ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static bool is_alnum(char c) { return is_alpha(c) || (c >= '0' && c <= '9'); }

// U+0080..U+009F of Windows-1252.
static const uint16_t cp1252[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

// The names of U+00A0..U+00FF, in order.
static const char *const latin1_names[96] = {
    "nbsp", "iexcl", "cent", "pound", "curren", "yen", "brvbar", "sect",
    "uml", "copy", "ordf", "laquo", "not", "shy", "reg", "macr",
    "deg", "plusmn", "sup2", "sup3", "acute", "micro", "para", "middot",
    "cedil", "sup1", "ordm", "raquo", "frac14", "frac12", "frac34", "iquest",
    "Agrave", "Aacute", "Acirc", "Atilde", "Auml", "Aring", "AElig", "Ccedil",
    "Egrave", "Eacute", "Ecirc", "Euml", "Igrave", "Iacute", "Icirc", "Iuml",
    "ETH", "Ntilde", "Ograve", "Oacute", "Ocirc", "Otilde", "Ouml", "times",
    "Oslash", "Ugrave", "Uacute", "Ucirc", "Uuml", "Yacute", "THORN", "szlig",
    "agrave", "aacute", "acirc", "atilde", "auml", "aring", "aelig", "ccedil",
    "egrave", "eacute", "ecirc", "euml", "igrave", "iacute", "icirc", "iuml",
    "eth", "ntilde", "ograve", "oacute", "ocirc", "otilde", "ouml", "divide",
    "oslash", "ugrave", "uacute", "ucirc", "uuml", "yacute", "thorn", "yuml",
};

// Names decoded also without the closing ';' (HTML5's legacy references; the Latin-1 names
// above are legacy too). Only these are tried for a reference with no ';'.
static const struct { const char *name; uint16_t cp; } legacy_named[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'},
    {"AMP", '&'}, {"LT", '<'}, {"GT", '>'}, {"QUOT", '"'}, {"COPY", 0xA9}, {"REG", 0xAE},
};

static const struct { const char *name; uint16_t cp; } named[] = {
    {"apos", '\''},
    {"hellip", 0x2026}, {"mdash", 0x2014}, {"ndash", 0x2013},
    {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"sbquo", 0x201A},
    {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"bdquo", 0x201E},
    {"bull", 0x2022}, {"trade", 0x2122}, {"euro", 0x20AC},
    {"dagger", 0x2020}, {"Dagger", 0x2021}, {"permil", 0x2030},
    {"lsaquo", 0x2039}, {"rsaquo", 0x203A}, {"prime", 0x2032}, {"Prime", 0x2033},
    {"larr", 0x2190}, {"uarr", 0x2191}, {"rarr", 0x2192}, {"darr", 0x2193},
    {"harr", 0x2194}, {"hearts", 0x2665}, {"minus", 0x2212}, {"infin", 0x221E},
    {"ne", 0x2260}, {"le", 0x2264}, {"ge", 0x2265},
    {"ensp", 0x2002}, {"emsp", 0x2003}, {"thinsp", 0x2009},
    {"zwnj", 0x200C}, {"zwj", 0x200D},
    {"OElig", 0x152}, {"oelig", 0x153}, {"Scaron", 0x160}, {"scaron", 0x161},
    {"Yuml", 0x178}, {"fnof", 0x192}, {"circ", 0x2C6}, {"tilde", 0x2DC},
};

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (lower(*a) != *b) return 0;
    return *a == *b;
}

int ui__html_charset_by_name(const char *name)
{
    static const struct { const char *name; int cs; } labels[] = {
        {"utf-8", UI__HTML_UTF8}, {"utf8", UI__HTML_UTF8},
        {"iso-8859-1", UI__HTML_LATIN1}, {"iso8859-1", UI__HTML_LATIN1},
        {"iso_8859-1", UI__HTML_LATIN1}, {"latin1", UI__HTML_LATIN1},
        {"windows-1252", UI__HTML_CP1252}, {"cp1252", UI__HTML_CP1252},
    };
    if (!name) return -1;
    for (size_t i = 0; i < sizeof labels / sizeof labels[0]; i++)
        if (ieq(name, labels[i].name)) return labels[i].cs;
    return -1;
}

static int utf8_put(char *out, uint32_t cp)
{
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | cp >> 6); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | cp >> 12); out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | cp >> 18); out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

// The code point of the name s[0..nl): any name, or only the legacy ones.
static bool lookup(const char *s, size_t nl, bool legacy_only, uint32_t *cp)
{
    for (size_t k = 0; k < 96; k++)
        if (strlen(latin1_names[k]) == nl && memcmp(latin1_names[k], s, nl) == 0) { *cp = 160 + (uint32_t)k; return true; }
    for (size_t k = 0; k < sizeof legacy_named / sizeof legacy_named[0]; k++)
        if (strlen(legacy_named[k].name) == nl && memcmp(legacy_named[k].name, s, nl) == 0) { *cp = legacy_named[k].cp; return true; }
    if (legacy_only) return false;
    for (size_t k = 0; k < sizeof named / sizeof named[0]; k++)
        if (strlen(named[k].name) == nl && memcmp(named[k].name, s, nl) == 0) { *cp = named[k].cp; return true; }
    return false;
}

// The reference at s[0] == '&': its code point and length, or 0 if it is none.
static size_t parse_ref(const char *s, size_t len, bool in_attr, uint32_t *cp)
{
    if (len < 3) return 0;
    if (s[1] == '#') {
        size_t i = 2;
        bool hex = s[i] == 'x' || s[i] == 'X';
        if (hex) i++;
        size_t first = i;
        uint32_t v = 0;
        for (; i < len; i++) {
            int d;
            if (s[i] >= '0' && s[i] <= '9') d = s[i] - '0';
            else if (hex && lower(s[i]) >= 'a' && lower(s[i]) <= 'f') d = lower(s[i]) - 'a' + 10;
            else break;
            if (v <= 0x10FFFF) v = v * (hex ? 16 : 10) + (uint32_t)d;
        }
        if (i == first) return 0;
        if (i < len && s[i] == ';') i++;
        if (v == 0 || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) v = 0xFFFD;
        else if (v >= 0x80 && v <= 0x9F) v = cp1252[v - 0x80];
        *cp = v;
        return i;
    }
    size_t n = 1;
    while (n < len && n < 10 && is_alnum(s[n])) n++;
    if (n == 1) return 0;
    if (n < len && s[n] == ';' && lookup(s + 1, n - 1, false, cp)) return n + 1;
    // No ';' (or an unknown name): the longest legacy name that starts the letters.
    for (size_t l = n - 1; l >= 2; l--) {
        if (!lookup(s + 1, l, true, cp)) continue;
        // In an attribute value "&copy=2" and "&copyx" are text (HTML5), so URLs survive.
        if (in_attr && l + 1 < len && (is_alnum(s[l + 1]) || s[l + 1] == '=')) return 0;
        return l + 1;
    }
    return 0;
}

size_t ui__html_decode_entities(char *s, size_t len, bool in_attr)
{
    size_t r = 0, w = 0;
    while (r < len) {
        uint32_t cp;
        size_t used;
        if (s[r] == '&' && (used = parse_ref(s + r, len - r, in_attr, &cp)) != 0) {
            w += (size_t)utf8_put(s + w, cp);   // never longer than the reference
            r += used;
        } else {
            s[w++] = s[r++];
        }
    }
    return w;
}

// ---- buffers ----

static int grow(char **buf, size_t *cap, size_t need)
{
    if (need + 1 <= *cap) return 0;     // one spare byte for a NUL
    size_t c = *cap ? *cap : 64;
    while (c < need + 1) c *= 2;
    char *p = realloc(*buf, c);
    if (!p) return -ENOMEM;
    *buf = p;
    *cap = c;
    return 0;
}

static int text_add(ui__html_tok *t, char c)
{
    if (grow(&t->text, &t->text_cap, t->text_len + 1)) return -ENOMEM;
    t->text[t->text_len++] = c;
    return 0;
}

static int tag_add(ui__html_tok *t, char c)
{
    if (t->tag_len >= MAX_TAG) return 0;
    if (grow(&t->tag, &t->tag_cap, t->tag_len + 1)) return -ENOMEM;
    t->tag[t->tag_len++] = c;
    if (!is_ws(c)) t->last = c;
    return 0;
}

static int flush_text(ui__html_tok *t)
{
    if (t->text_len == 0) return 0;
    t->text[t->text_len] = 0;
    size_t n = ui__html_decode_entities(t->text, t->text_len, false);
    t->text_len = 0;
    if (n == 0) return 0;
    t->text[n] = 0;
    ui__html_token tok = { .kind = UI__HTML_TEXT, .text = t->text, .len = n };
    return t->cb(t->ctx, &tok);
}

// ---- tags ----

static bool is_raw_name(const char *n)
{
    return !strcmp(n, "script") || !strcmp(n, "style") || !strcmp(n, "textarea") || !strcmp(n, "title");
}

// Parses the collected tag (in place: names lower-cased, values decoded) and emits it.
static int finish_tag(ui__html_tok *t)
{
    int err = flush_text(t);
    if (err) return err;
    char *p = t->tag, *e = t->tag + t->tag_len;
    *e = 0;
    t->state = S_DATA;

    char *name = p;
    while (p < e && !is_ws(*p) && *p != '/') { *p = lower(*p); p++; }
    bool slash = *p == '/';
    if (p < e) *p++ = 0;

    ui__html_token tok = { .kind = t->tag_end ? UI__HTML_END : UI__HTML_START, .name = name,
                           .attrs = t->attrs };
    if (!t->tag_end) {
        int n = 0;
        for (;;) {
            while (p < e && (is_ws(*p) || *p == '/')) { if (*p == '/') slash = true; else if (!is_ws(*p)) slash = false; p++; }
            if (p >= e) break;
            slash = false;
            char *an = p;
            if (*p == '=') p++;         // a stray '=' starts the name
            while (p < e && !is_ws(*p) && *p != '=' && *p != '/') { *p = lower(*p); p++; }
            char d = p < e ? *p : 0;
            bool at_end = p >= e;
            *p = 0;                     // p == e is the spare NUL
            if (!at_end) p++;
            char *val = (char *)"";
            if (d == '/') slash = true;
            if (is_ws(d) || d == '=') {
                while (p < e && is_ws(*p)) p++;
                if (d == '=' || (p < e && *p == '=')) {
                    if (d != '=') p++;
                    while (p < e && is_ws(*p)) p++;
                    char *vs, *ve;
                    if (p < e && (*p == '"' || *p == '\'')) {
                        char q = *p++;
                        vs = p;
                        while (p < e && *p != q) p++;
                        ve = p;
                        if (p < e) p++;
                    } else {
                        vs = p;
                        while (p < e && !is_ws(*p)) p++;
                        ve = p;
                        if (p < e) p++;
                    }
                    size_t vn = ui__html_decode_entities(vs, (size_t)(ve - vs), true);
                    vs[vn] = 0;         // vs+vn <= ve <= e: the byte is ours
                    val = vs;
                }
            }
            bool dup = false;
            for (int k = 0; k < n; k++) if (!strcmp(t->attrs[k].name, an)) dup = true;
            if (!dup && n < UI__HTML_MAX_ATTRS) { t->attrs[n].name = an; t->attrs[n].value = val; n++; }
        }
        tok.nattrs = n;
        tok.self_closing = slash;
    }
    err = t->cb(t->ctx, &tok);
    if (err) return err;
    if (!t->tag_end && is_raw_name(name)) {
        strncpy(t->raw, name, sizeof t->raw - 1);
        t->raw[sizeof t->raw - 1] = 0;
        t->state = S_RAW;
    }
    return 0;
}

// ---- the state machine, one decoded byte at a time ----

static int step(ui__html_tok *t, char c);

static int raw_step(ui__html_tok *t, char c)
{
    size_t nl = strlen(t->raw);
    bool keep = t->raw[0] == 't';       // textarea, title
    int err = text_add(t, c);
    if (err) return err;
    if (c == '>' || c == '/' || is_ws(c)) {
        size_t tl = nl + 3;             // "</" + name + c
        if (t->text_len >= tl && t->text[t->text_len - tl] == '<' && t->text[t->text_len - tl + 1] == '/') {
            size_t i = 0;
            while (i < nl && lower(t->text[t->text_len - tl + 2 + i]) == t->raw[i]) i++;
            if (i == nl) {
                t->text_len -= tl;
                if (keep) { err = flush_text(t); if (err) return err; }
                t->text_len = 0;
                ui__html_token tok = { .kind = UI__HTML_END, .name = t->raw };
                t->state = c == '>' ? S_DATA : S_SKIP_GT;
                return t->cb(t->ctx, &tok);
            }
        }
    }
    if (!keep && t->text_len > SKIP_KEEP) {     // discarded text: keep only what could start the end tag
        memmove(t->text, t->text + t->text_len - (nl + 2), nl + 2);
        t->text_len = nl + 2;
    }
    return 0;
}

static int step(ui__html_tok *t, char c)
{
    switch (t->state) {
    case S_DATA:
        if (c == '<') { t->state = S_LT; return 0; }
        return text_add(t, c);
    case S_LT:
        if (is_alpha(c)) {
            t->tag_len = 0; t->tag_end = false; t->quote = 0; t->last = 0;
            t->state = S_TAG;
            return tag_add(t, c);
        }
        if (c == '/') { t->state = S_END_LT; return 0; }
        if (c == '!') { t->state = S_BANG; t->bang = 0; return 0; }
        if (c == '?') { t->state = S_BOGUS; return 0; }
        t->state = S_DATA;
        if (text_add(t, '<')) return -ENOMEM;
        return step(t, c);
    case S_END_LT:
        if (is_alpha(c)) {
            t->tag_len = 0; t->tag_end = true; t->quote = 0; t->last = 0;
            t->state = S_TAG;
            return tag_add(t, c);
        }
        t->state = S_DATA;
        if (text_add(t, '<') || text_add(t, '/')) return -ENOMEM;
        return step(t, c);
    case S_TAG:
        if (t->quote) {
            if (c == t->quote) t->quote = 0;
        } else if (c == '>') {
            return finish_tag(t);
        } else if ((c == '"' || c == '\'') && t->last == '=') {
            t->quote = c;
        }
        return tag_add(t, c);
    case S_BANG:
        if (c == '-' && t->bang < 2) { t->bang++; if (t->bang == 2) { t->state = S_COMMENT; t->dashes = 2; } return 0; }
        t->state = S_BOGUS;
        return step(t, c);
    case S_COMMENT:
        if (c == '-') t->dashes++;
        else if (c == '>' && t->dashes >= 2) t->state = S_DATA;
        else t->dashes = 0;
        return 0;
    case S_BOGUS:
    case S_SKIP_GT:
        if (c == '>') t->state = S_DATA;
        return 0;
    case S_RAW:
        return raw_step(t, c);
    }
    return 0;
}

// ---- the charset decoder ----

static int put_cp(ui__html_tok *t, uint32_t cp)
{
    char b[4];
    int n = utf8_put(b, cp);
    for (int i = 0; i < n; i++) {
        int err = step(t, b[i]);
        if (err) return err;
    }
    return 0;
}

static int decode_byte(ui__html_tok *t, unsigned char b)
{
    if (t->charset == UI__HTML_LATIN1) return put_cp(t, b);
    if (t->charset == UI__HTML_CP1252) return put_cp(t, b >= 0x80 && b <= 0x9F ? cp1252[b - 0x80] : b);

    if (t->need > 0) {
        if ((b & 0xC0) == 0x80) {
            t->cp = t->cp << 6 | (b & 0x3F);
            if (--t->need > 0) return 0;
            bool bad = t->cp < t->mincp || t->cp > 0x10FFFF || (t->cp >= 0xD800 && t->cp <= 0xDFFF);
            return put_cp(t, bad ? 0xFFFD : t->cp);
        }
        t->need = 0;                    // cut short: the byte starts over below
        int err = put_cp(t, 0xFFFD);
        if (err) return err;
    }
    if (b < 0x80) return step(t, (char)b);
    if (b >= 0xC2 && b <= 0xDF) { t->need = 1; t->cp = b & 0x1F; t->mincp = 0x80; return 0; }
    if ((b & 0xF0) == 0xE0) { t->need = 2; t->cp = b & 0x0F; t->mincp = 0x800; return 0; }
    if (b >= 0xF0 && b <= 0xF4) { t->need = 3; t->cp = b & 0x07; t->mincp = 0x10000; return 0; }
    return put_cp(t, 0xFFFD);
}

// ---- interface ----

void ui__html_tok_init(ui__html_tok *t, int charset, ui__html_cb cb, void *ctx)
{
    memset(t, 0, sizeof *t);
    t->cb = cb;
    t->ctx = ctx;
    t->charset = charset;
    t->state = S_DATA;
}

int ui__html_tok_feed(ui__html_tok *t, const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        int err = decode_byte(t, (unsigned char)data[i]);
        if (err) return err;
    }
    return 0;
}

int ui__html_tok_end(ui__html_tok *t)
{
    int err = 0;
    if (t->need > 0) { t->need = 0; err = put_cp(t, 0xFFFD); }
    if (!err) {
        switch (t->state) {
        case S_LT: err = text_add(t, '<'); break;
        case S_END_LT: err = text_add(t, '<') ? -ENOMEM : text_add(t, '/'); break;
        case S_TAG: err = finish_tag(t); break;
        case S_RAW: if (t->raw[0] != 't') t->text_len = 0; break;
        default: break;
        }
    }
    if (!err) err = flush_text(t);
    t->state = S_DATA;
    return err;
}

void ui__html_tok_free(ui__html_tok *t)
{
    free(t->text);
    free(t->tag);
    t->text = t->tag = NULL;
    t->text_cap = t->tag_cap = t->text_len = t->tag_len = 0;
}
