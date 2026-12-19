// IMAP response parser (task 8.18b). See imap_parse.h.
#include "imap_parse.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "mime.h"

// strndup is not in the program ABI.
static char *dup_n(const char *s, size_t n)
{
    char *p = malloc(n + 1);
    if (p != NULL) {
        memcpy(p, s, n);
        p[n] = '\0';
    }
    return p;
}

#define MAX_DEPTH 16        // nesting of lists / multiparts
#define MAX_ADDRS 100
#define RAW_WORD  1024      // longest header text sent to mime_decode_words

// ---------------------------------------------------------------------------
// Tokenizer: atoms, quoted strings, literals, NIL and parentheses.

typedef enum { T_EOF, T_LP, T_RP, T_ATOM, T_STR, T_NIL, T_ERR } tk_t;

typedef struct {
    tk_t kind;
    const char *s;      // atom text, string contents (still escaped when quoted)
    size_t n;
    bool esc;           // quoted string with backslashes
} tok_t;

typedef struct {
    const char *p, *end;
    const char *why;    // first error
} rd_t;

static tk_t fail(rd_t *r, const char *why)
{
    if (r->why == NULL)
        r->why = why;
    return T_ERR;
}

static tk_t next(rd_t *r, tok_t *t)
{
    t->s = r->p;
    t->n = 0;
    t->esc = false;
    while (r->p < r->end && *r->p == ' ')
        r->p++;
    if (r->p >= r->end || *r->p == '\r' || *r->p == '\n')
        return t->kind = T_EOF;
    char c = *r->p;
    if (c == '(') {
        r->p++;
        return t->kind = T_LP;
    }
    if (c == ')') {
        r->p++;
        return t->kind = T_RP;
    }
    if (c == '"') {
        const char *q = r->p + 1;
        while (q < r->end && *q != '"') {
            if (*q == '\r' || *q == '\n')
                return t->kind = fail(r, "newline in quoted string");
            if (*q == '\\') {
                t->esc = true;
                q++;
                if (q >= r->end)
                    break;
            }
            q++;
        }
        if (q >= r->end)
            return t->kind = fail(r, "unterminated quoted string");
        t->s = r->p + 1;
        t->n = (size_t)(q - t->s);
        r->p = q + 1;
        return t->kind = T_STR;
    }
    if (c == '{') {
        const char *q = r->p + 1;
        uint64_t n = 0;
        if (q >= r->end || !isdigit((unsigned char)*q))
            return t->kind = fail(r, "bad literal length");
        while (q < r->end && isdigit((unsigned char)*q)) {
            n = n * 10 + (uint64_t)(*q - '0');
            if (n > 0x7fffffff)
                return t->kind = fail(r, "literal too large");
            q++;
        }
        if (q >= r->end || *q != '}')
            return t->kind = fail(r, "bad literal length");
        q++;
        if (q < r->end && *q == '\r')
            q++;
        if (q >= r->end || *q != '\n')
            return t->kind = fail(r, "literal without line break");
        q++;
        if ((uint64_t)(r->end - q) < n)
            return t->kind = fail(r, "short literal");
        t->s = q;
        t->n = (size_t)n;
        r->p = q + n;
        return t->kind = T_STR;
    }
    const char *q = r->p;
    int depth = 0;
    while (q < r->end && *q != '\r' && *q != '\n') {
        char ch = *q;
        if (depth == 0 && (ch == ' ' || ch == '(' || ch == ')' || ch == '"'))
            break;
        if (ch == '[')
            depth++;
        else if (ch == ']' && depth > 0)
            depth--;
        q++;
    }
    t->s = r->p;
    t->n = (size_t)(q - r->p);
    r->p = q;
    if (t->n == 3 && strncasecmp(t->s, "NIL", 3) == 0)
        return t->kind = T_NIL;
    return t->kind = T_ATOM;
}

static tk_t peek(rd_t *r, tok_t *t)
{
    const char *p = r->p;
    const char *why = r->why;
    tk_t k = next(r, t);
    r->p = p;
    r->why = why;
    return k;
}

// Copies an atom or string (unescaping a quoted one); NIL gives "". Cuts at a
// UTF-8 boundary. Returns the length written.
static size_t tok_copy(const tok_t *t, char *out, size_t size)
{
    size_t o = 0;
    if (size == 0)
        return 0;
    if (t->kind == T_ATOM || t->kind == T_STR) {
        for (size_t i = 0; i < t->n && o < size - 1; i++) {
            char c = t->s[i];
            if (t->esc && c == '\\' && i + 1 < t->n)
                c = t->s[++i];
            out[o++] = c;
        }
        if (o == size - 1 && o < t->n) {
            // Cut: do not leave half a UTF-8 sequence.
            size_t j = o;
            while (j > 0 && ((unsigned char)out[j - 1] & 0xC0) == 0x80)
                j--;
            if (j > 0 && ((unsigned char)out[j - 1] & 0x80) != 0) {
                unsigned char lead = (unsigned char)out[j - 1];
                size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
                if (o - (j - 1) < need)
                    o = j - 1;
            }
        }
    }
    out[o] = '\0';
    return o;
}

static bool tok_is(const tok_t *t, const char *word)
{
    return t->kind == T_ATOM && strlen(word) == t->n && strncasecmp(t->s, word, t->n) == 0;
}

static bool tok_num(const tok_t *t, uint32_t *v)
{
    if (t->kind != T_ATOM || t->n == 0 || t->n > 10)
        return false;
    uint64_t n = 0;
    for (size_t i = 0; i < t->n; i++) {
        if (!isdigit((unsigned char)t->s[i]))
            return false;
        n = n * 10 + (uint64_t)(t->s[i] - '0');
    }
    if (n > 0xffffffffu)
        return false;
    *v = (uint32_t)n;
    return true;
}

// Skips the rest of a list whose "(" was read.
static int skip_list(rd_t *r, int depth)
{
    if (depth > MAX_DEPTH) {
        fail(r, "lists nested too deep");
        return -1;
    }
    for (;;) {
        tok_t t;
        switch (next(r, &t)) {
        case T_RP:
            return 0;
        case T_LP:
            if (skip_list(r, depth + 1) < 0)
                return -1;
            break;
        case T_EOF:
            fail(r, "unbalanced parenthesis");
            return -1;
        case T_ERR:
            return -1;
        default:
            break;
        }
    }
}

// Skips one value: an atom, a string or a whole list.
static int skip_val(rd_t *r)
{
    tok_t t;
    switch (next(r, &t)) {
    case T_LP:
        return skip_list(r, 1);
    case T_ATOM: case T_STR: case T_NIL:
        return 0;
    case T_ERR:
        return -1;
    default:
        fail(r, "value expected");
        return -1;
    }
}

// ---------------------------------------------------------------------------
// Pieces: flags, addresses, envelope.

static uint32_t flag_bit(const tok_t *t)
{
    static const struct { const char *name; uint32_t bit; } tab[] = {
        { "\\Seen", IMAP_F_SEEN }, { "\\Answered", IMAP_F_ANSWERED },
        { "\\Flagged", IMAP_F_FLAGGED }, { "\\Deleted", IMAP_F_DELETED },
        { "\\Draft", IMAP_F_DRAFT }, { "\\Recent", IMAP_F_RECENT },
    };
    for (size_t i = 0; i < sizeof tab / sizeof tab[0]; i++)
        if (tok_is(t, tab[i].name))
            return tab[i].bit;
    return 0;
}

// `(\Seen \Flagged $Other)` -> mask. "(" not read yet.
static int parse_flags(rd_t *r, uint32_t *mask)
{
    tok_t t;
    if (next(r, &t) != T_LP) {
        fail(r, "flag list expected");
        return -1;
    }
    *mask = 0;
    for (;;) {
        tk_t k = next(r, &t);
        if (k == T_RP)
            return 0;
        if (k != T_ATOM) {
            fail(r, "bad flag list");
            return -1;
        }
        *mask |= flag_bit(&t);
    }
}

static int str_field(rd_t *r, char *out, size_t size)
{
    tok_t t;
    tk_t k = next(r, &t);
    if (k != T_STR && k != T_NIL && k != T_ATOM) {
        if (k != T_ERR)
            fail(r, "string expected");
        return -1;
    }
    tok_copy(&t, out, size);
    return 0;
}

// A header-ish string: copied, then RFC 2047 decoded.
static int decoded_field(rd_t *r, char *out, size_t size)
{
    char raw[RAW_WORD];
    if (str_field(r, raw, sizeof raw) < 0)
        return -1;
    mime_decode_words(raw, out, size);
    return 0;
}

static void addrs_free(imap_addrs_t *a)
{
    free(a->v);
    a->v = NULL;
    a->n = 0;
}

// NIL or `((name adl mailbox host) ...)`.
static int parse_addrs(rd_t *r, imap_addrs_t *a)
{
    tok_t t;
    tk_t k = next(r, &t);
    if (k == T_NIL)
        return 0;
    if (k != T_LP) {
        if (k != T_ERR)
            fail(r, "address list expected");
        return -1;
    }
    for (;;) {
        k = next(r, &t);
        if (k == T_RP)
            return 0;
        if (k != T_LP) {
            if (k != T_ERR)
                fail(r, "address expected");
            return -1;
        }
        char name[RAW_WORD], adl[8], mbox[64], host[60];
        tok_t m, h;
        if (str_field(r, name, sizeof name) < 0 || str_field(r, adl, sizeof adl) < 0)
            return -1;
        if (next(r, &m) == T_ERR || next(r, &h) == T_ERR)
            return -1;
        if (next(r, &t) != T_RP) {
            fail(r, "address not closed");
            return -1;
        }
        // A group marker has a NIL host (start: mailbox is the group name, end: both NIL).
        if (m.kind == T_NIL || h.kind == T_NIL || (m.kind != T_STR && m.kind != T_ATOM) ||
            (h.kind != T_STR && h.kind != T_ATOM))
            continue;
        if (a->n >= MAX_ADDRS)
            continue;
        imap_addr_t *v = realloc(a->v, (a->n + 1) * sizeof *v);
        if (v == NULL) {
            fail(r, "out of memory");
            return -1;
        }
        a->v = v;
        imap_addr_t *e = &v[a->n++];
        tok_copy(&m, mbox, sizeof mbox);
        tok_copy(&h, host, sizeof host);
        snprintf(e->addr, sizeof e->addr, "%s@%s", mbox, host);
        mime_decode_words(name, e->name, sizeof e->name);
    }
}

// "(" not read yet. Order: date subject from sender reply-to to cc bcc in-reply-to message-id.
static int parse_envelope(rd_t *r, imap_envelope_t *e)
{
    tok_t t;
    if (next(r, &t) != T_LP) {
        fail(r, "envelope expected");
        return -1;
    }
    if (str_field(r, e->date, sizeof e->date) < 0 || decoded_field(r, e->subject, sizeof e->subject) < 0 ||
        parse_addrs(r, &e->from) < 0 || skip_val(r) < 0 || parse_addrs(r, &e->reply_to) < 0 ||
        parse_addrs(r, &e->to) < 0 || parse_addrs(r, &e->cc) < 0 || skip_val(r) < 0 ||
        str_field(r, e->in_reply_to, sizeof e->in_reply_to) < 0 ||
        str_field(r, e->message_id, sizeof e->message_id) < 0)
        return -1;
    if (next(r, &t) != T_RP) {
        fail(r, "envelope not closed");
        return -1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// BODYSTRUCTURE.

static void lower(char *s)
{
    for (; *s; s++)
        *s = (char)tolower((unsigned char)*s);
}

// Appends `; name="value"` (escaped) to a synthetic Content-Type value, so that
// mime_param does the RFC 2231 and encoded-word work.
static void synth_add(char *syn, size_t size, const char *name, const char *value)
{
    size_t o = strlen(syn);
    int w = snprintf(syn + o, size - o, "; %s=\"", name);
    if (w < 0 || (size_t)w >= size - o)
        return;
    o += (size_t)w;
    for (; *value && o + 3 < size; value++) {
        if (*value == '"' || *value == '\\')
            syn[o++] = '\\';
        syn[o++] = *value;
    }
    if (o + 2 <= size) {
        syn[o++] = '"';
        syn[o] = '\0';
    }
}

// NIL or `("name" "value" ...)` into a synthetic parameter string.
static int read_params(rd_t *r, char *syn, size_t size)
{
    tok_t t;
    snprintf(syn, size, "x");
    tk_t k = next(r, &t);
    if (k == T_NIL)
        return 0;
    if (k != T_LP) {
        if (k != T_ERR)
            fail(r, "parameter list expected");
        return -1;
    }
    for (;;) {
        char name[48], value[400];
        tok_t n;
        k = next(r, &n);
        if (k == T_RP)
            return 0;
        if (k != T_STR && k != T_ATOM) {
            if (k != T_ERR)
                fail(r, "parameter name expected");
            return -1;
        }
        tok_copy(&n, name, sizeof name);
        if (str_field(r, value, sizeof value) < 0)
            return -1;
        synth_add(syn, size, name, value);
    }
}

// NIL or `("ATTACHMENT" ("FILENAME" "x"))`.
static int read_disposition(rd_t *r, mime_part_t *p)
{
    tok_t t;
    tk_t k = next(r, &t);
    if (k == T_NIL)
        return 0;
    if (k != T_LP) {
        if (k != T_ERR)
            fail(r, "disposition expected");
        return -1;
    }
    char syn[1024];
    if (str_field(r, p->disposition, sizeof p->disposition) < 0 || read_params(r, syn, sizeof syn) < 0)
        return -1;
    lower(p->disposition);
    char fn[256];
    if (mime_param(syn, "filename", fn, sizeof fn) >= 0)
        snprintf(p->filename, sizeof p->filename, "%s", fn);
    if (next(r, &t) != T_RP) {
        fail(r, "disposition not closed");
        return -1;
    }
    return 0;
}

// Skips what is left of a list up to its ")" (extension data).
static int skip_rest(rd_t *r)
{
    return skip_list(r, 1);
}

static void part_contents_free(mime_part_t *p)
{
    for (size_t i = 0; i < p->nkids; i++)
        part_contents_free(&p->kids[i]);
    free(p->kids);
    p->kids = NULL;
    p->nkids = 0;
}

void imap_part_free(mime_part_t *root)
{
    if (root == NULL)
        return;
    part_contents_free(root);
    free(root);
}

// "(" not read yet. `sec` is this part's section ("" for the root).
static int parse_body(rd_t *r, mime_part_t *p, const char *sec, int depth)
{
    tok_t t;
    if (depth > 8) {
        fail(r, "body structure nested too deep");
        return -1;
    }
    if (next(r, &t) != T_LP) {
        fail(r, "body structure expected");
        return -1;
    }
    char syn[1024];
    if (peek(r, &t) == T_LP) {
        // multipart: the parts, then subtype, [params, disposition, ...]
        snprintf(p->type, sizeof p->type, "multipart");
        snprintf(p->section, sizeof p->section, "%s", sec);
        while (peek(r, &t) == T_LP) {
            char csec[24];
            if (sec[0])
                snprintf(csec, sizeof csec, "%s.%zu", sec, p->nkids + 1);
            else
                snprintf(csec, sizeof csec, "%zu", p->nkids + 1);
            mime_part_t *k = realloc(p->kids, (p->nkids + 1) * sizeof *k);
            if (k == NULL) {
                fail(r, "out of memory");
                return -1;
            }
            p->kids = k;
            memset(&k[p->nkids], 0, sizeof *k);
            p->nkids++;
            if (parse_body(r, &p->kids[p->nkids - 1], csec, depth + 1) < 0)
                return -1;
        }
        if (str_field(r, p->subtype, sizeof p->subtype) < 0)
            return -1;
        lower(p->subtype);
        if (peek(r, &t) != T_RP) {
            if (read_params(r, syn, sizeof syn) < 0)
                return -1;
            if (peek(r, &t) != T_RP && read_disposition(r, p) < 0)
                return -1;
        }
        return skip_rest(r);
    }

    snprintf(p->section, sizeof p->section, "%s", sec[0] ? sec : "1");
    if (str_field(r, p->type, sizeof p->type) < 0 || str_field(r, p->subtype, sizeof p->subtype) < 0)
        return -1;
    lower(p->type);
    lower(p->subtype);
    if (read_params(r, syn, sizeof syn) < 0)
        return -1;
    char cs[40];
    if (mime_param(syn, "charset", cs, sizeof cs) >= 0)
        snprintf(p->charset, sizeof p->charset, "%s", cs);
    char nm[256] = "";
    mime_param(syn, "name", nm, sizeof nm);

    char desc[8];
    tok_t sz;
    if (str_field(r, p->id, sizeof p->id) < 0 || str_field(r, desc, sizeof desc) < 0 ||
        str_field(r, p->encoding, sizeof p->encoding) < 0)
        return -1;
    lower(p->encoding);
    if (next(r, &sz) != T_ATOM || !tok_num(&sz, &p->size)) {
        if (r->why == NULL)
            fail(r, "part size expected");
        return -1;
    }
    if (strcmp(p->type, "text") == 0) {
        if (skip_val(r) < 0)                    // lines
            return -1;
    } else if (strcmp(p->type, "message") == 0 && strcmp(p->subtype, "rfc822") == 0) {
        if (skip_val(r) < 0 || skip_val(r) < 0 || skip_val(r) < 0)  // envelope, body, lines
            return -1;
    }
    if (peek(r, &t) != T_RP) {
        if (skip_val(r) < 0)                    // md5
            return -1;
        if (peek(r, &t) != T_RP && read_disposition(r, p) < 0)
            return -1;
    }
    if (p->filename[0] == '\0')
        snprintf(p->filename, sizeof p->filename, "%s", nm);
    return skip_rest(r);
}

// ---------------------------------------------------------------------------
// FETCH, LIST, status text.

static void fetch_free(imap_fetch_t *f)
{
    addrs_free(&f->env.from);
    addrs_free(&f->env.reply_to);
    addrs_free(&f->env.to);
    addrs_free(&f->env.cc);
    imap_part_free(f->body);
    free(f->data);
    memset(f, 0, sizeof *f);
}

// "(" not read yet.
static int parse_fetch(rd_t *r, imap_fetch_t *f)
{
    tok_t t;
    if (next(r, &t) != T_LP) {
        fail(r, "FETCH data expected");
        return -1;
    }
    for (;;) {
        tk_t k = next(r, &t);
        if (k == T_RP)
            return 0;
        if (k != T_ATOM) {
            if (k != T_ERR)
                fail(r, "FETCH item name expected");
            return -1;
        }
        if (tok_is(&t, "UID")) {
            tok_t v;
            if (next(r, &v) != T_ATOM || !tok_num(&v, &f->uid)) {
                fail(r, "bad UID");
                return -1;
            }
        } else if (tok_is(&t, "RFC822.SIZE")) {
            tok_t v;
            if (next(r, &v) != T_ATOM || !tok_num(&v, &f->size)) {
                fail(r, "bad RFC822.SIZE");
                return -1;
            }
        } else if (tok_is(&t, "FLAGS")) {
            if (parse_flags(r, &f->flags) < 0)
                return -1;
            f->has_flags = true;
        } else if (tok_is(&t, "INTERNALDATE")) {
            if (str_field(r, f->internaldate, sizeof f->internaldate) < 0)
                return -1;
        } else if (tok_is(&t, "ENVELOPE")) {
            if (parse_envelope(r, &f->env) < 0)
                return -1;
            f->has_envelope = true;
        } else if (tok_is(&t, "BODYSTRUCTURE") || tok_is(&t, "BODY")) {
            mime_part_t *root = calloc(1, sizeof *root);
            if (root == NULL) {
                fail(r, "out of memory");
                return -1;
            }
            imap_part_free(f->body);
            f->body = root;
            if (parse_body(r, root, "", 0) < 0)
                return -1;
        } else if (t.n > 5 && strncasecmp(t.s, "BODY[", 5) == 0) {
            const char *close = memchr(t.s, ']', t.n);
            if (close == NULL) {
                fail(r, "bad BODY[] item");
                return -1;
            }
            size_t sl = (size_t)(close - (t.s + 5));
            snprintf(f->section, sizeof f->section, "%.*s", (int)sl, t.s + 5);
            tok_t v;
            tk_t vk = next(r, &v);
            if (vk != T_STR && vk != T_NIL) {
                if (vk != T_ERR)
                    fail(r, "BODY[] data expected");
                return -1;
            }
            char *d = malloc(v.kind == T_STR ? v.n + 1 : 1);
            if (d == NULL) {
                fail(r, "out of memory");
                return -1;
            }
            if (v.kind == T_STR && v.esc) {
                v.n = tok_copy(&v, d, v.n + 1);
            } else if (v.kind == T_STR) {
                memcpy(d, v.s, v.n);
                d[v.n] = '\0';
            } else {
                d[0] = '\0';
                v.n = 0;
            }
            free(f->data);
            f->data = d;
            f->data_len = v.n;
            f->has_data = true;
        } else if (skip_val(r) < 0) {
            return -1;
        }
    }
}

static uint32_t list_attr(const tok_t *t)
{
    static const struct { const char *name; uint32_t bit; } tab[] = {
        { "\\Noselect", IMAP_L_NOSELECT }, { "\\NonExistent", IMAP_L_NOSELECT },
        { "\\Noinferiors", IMAP_L_NOINFERIORS }, { "\\Marked", IMAP_L_MARKED },
        { "\\Unmarked", IMAP_L_UNMARKED }, { "\\HasChildren", IMAP_L_HASCHILDREN },
        { "\\HasNoChildren", IMAP_L_HASNOCHILDREN }, { "\\Trash", IMAP_L_TRASH },
        { "\\Sent", IMAP_L_SENT }, { "\\Drafts", IMAP_L_DRAFTS }, { "\\Junk", IMAP_L_JUNK },
        { "\\All", IMAP_L_ALL }, { "\\Archive", IMAP_L_ARCHIVE }, { "\\Flagged", IMAP_L_FLAGGED },
        { "\\Important", IMAP_L_IMPORTANT },
    };
    for (size_t i = 0; i < sizeof tab / sizeof tab[0]; i++)
        if (tok_is(t, tab[i].name))
            return tab[i].bit;
    return 0;
}

// After the word LIST: `(attrs) "delim" name`.
static int parse_list(rd_t *r, imap_folder_t *f)
{
    tok_t t;
    if (next(r, &t) != T_LP) {
        fail(r, "LIST attributes expected");
        return -1;
    }
    for (;;) {
        tk_t k = next(r, &t);
        if (k == T_RP)
            break;
        if (k != T_ATOM) {
            fail(r, "bad LIST attributes");
            return -1;
        }
        f->attrs |= list_attr(&t);
    }
    tk_t k = next(r, &t);
    if (k == T_STR && t.n >= 1) {
        char d[4];
        tok_copy(&t, d, sizeof d);
        f->delim = d[0];
    } else if (k != T_NIL) {
        if (k != T_ERR)
            fail(r, "LIST delimiter expected");
        return -1;
    }
    k = next(r, &t);
    if (k != T_ATOM && k != T_STR) {
        if (k != T_ERR)
            fail(r, "LIST name expected");
        return -1;
    }
    tok_copy(&t, f->raw, sizeof f->raw);
    if (imap_utf7_decode(f->raw, f->name, sizeof f->name) < 0)
        snprintf(f->name, sizeof f->name, "%s", f->raw);
    return 0;
}

// The text after OK/NO/BAD/...: optional `[CODE n]`, then free text.
static void parse_status_text(const char *p, const char *end, imap_resp_t *o)
{
    while (p < end && *p == ' ')
        p++;
    if (p < end && *p == '[') {
        const char *close = memchr(p, ']', (size_t)(end - p));
        if (close != NULL) {
            const char *q = p + 1;
            size_t cl = 0;
            while (q + cl < close && q[cl] != ' ')
                cl++;
            snprintf(o->code, sizeof o->code, "%.*s", (int)cl, q);
            for (char *c = o->code; *c; c++)
                *c = (char)toupper((unsigned char)*c);
            const char *arg = q + cl;
            while (arg < close && *arg == ' ')
                arg++;
            if (strcmp(o->code, "CAPABILITY") == 0) {
                free(o->caps);
                o->caps = dup_n(arg, (size_t)(close - arg));
            } else if (arg < close && isdigit((unsigned char)*arg)) {
                uint64_t n = 0;
                const char *d = arg;
                while (d < close && isdigit((unsigned char)*d) && n <= 0xffffffffu)
                    n = n * 10 + (uint64_t)(*d++ - '0');
                if (n <= 0xffffffffu) {
                    o->code_num = (uint32_t)n;
                    o->has_code_num = true;
                    // A second number, as in [APPENDUID validity uid].
                    while (d < close && *d == ' ')
                        d++;
                    if (d < close && isdigit((unsigned char)*d)) {
                        uint64_t n2 = 0;
                        while (d < close && isdigit((unsigned char)*d) && n2 <= 0xffffffffu)
                            n2 = n2 * 10 + (uint64_t)(*d++ - '0');
                        if (n2 <= 0xffffffffu) {
                            o->code_num2 = (uint32_t)n2;
                            o->has_code_num2 = true;
                        }
                    }
                }
            }
            p = close + 1;
            while (p < end && *p == ' ')
                p++;
        }
    }
    size_t n = 0;
    while (p + n < end && p[n] != '\r' && p[n] != '\n')
        n++;
    snprintf(o->text, sizeof o->text, "%.*s", (int)n, p);
}

static imap_status_t status_word(const tok_t *t)
{
    if (tok_is(t, "OK"))
        return IMAP_OK;
    if (tok_is(t, "NO"))
        return IMAP_NO;
    if (tok_is(t, "BAD"))
        return IMAP_BAD;
    if (tok_is(t, "PREAUTH"))
        return IMAP_PREAUTH;
    if (tok_is(t, "BYE"))
        return IMAP_BYE;
    return IMAP_ST_NONE;
}

static int parse_untagged(rd_t *r, imap_resp_t *o)
{
    tok_t t;
    tk_t k = next(r, &t);
    if (k != T_ATOM) {
        if (k != T_ERR)
            fail(r, "untagged response without a keyword");
        return -1;
    }
    uint32_t num;
    if (tok_num(&t, &num)) {
        o->num = num;
        k = next(r, &t);
        if (k != T_ATOM) {
            if (k != T_ERR)
                fail(r, "message data without a keyword");
            return -1;
        }
        if (tok_is(&t, "EXISTS"))
            o->data = IMAP_D_EXISTS;
        else if (tok_is(&t, "RECENT"))
            o->data = IMAP_D_RECENT;
        else if (tok_is(&t, "EXPUNGE"))
            o->data = IMAP_D_EXPUNGE;
        else if (tok_is(&t, "FETCH")) {
            o->data = IMAP_D_FETCH;
            o->fetch.seq = num;
            return parse_fetch(r, &o->fetch);
        } else
            o->data = IMAP_D_OTHER;
        return 0;
    }
    imap_status_t st = status_word(&t);
    if (st != IMAP_ST_NONE) {
        o->status = st;
        parse_status_text(r->p, r->end, o);
        return 0;
    }
    if (tok_is(&t, "CAPABILITY")) {
        const char *s = r->p;
        while (s < r->end && *s == ' ')
            s++;
        size_t n = 0;
        while (s + n < r->end && s[n] != '\r' && s[n] != '\n')
            n++;
        o->caps = dup_n(s, n);
        if (o->caps == NULL) {
            fail(r, "out of memory");
            return -1;
        }
        o->data = IMAP_D_CAPABILITY;
    } else if (tok_is(&t, "LIST") || tok_is(&t, "LSUB")) {
        o->data = IMAP_D_LIST;
        return parse_list(r, &o->folder);
    } else if (tok_is(&t, "FLAGS")) {
        o->data = IMAP_D_FLAGS;
        return parse_flags(r, &o->flags);
    } else if (tok_is(&t, "SEARCH")) {
        o->data = IMAP_D_SEARCH;
        size_t cap = 0;
        for (;;) {
            uint32_t v;
            k = next(r, &t);
            if (k == T_EOF)
                break;
            if (k != T_ATOM || !tok_num(&t, &v)) {
                if (k != T_ERR)
                    fail(r, "bad SEARCH number");
                return -1;
            }
            if (o->nuids == cap) {
                cap = cap ? cap * 2 : 64;
                uint32_t *u = realloc(o->uids, cap * sizeof *u);
                if (u == NULL) {
                    fail(r, "out of memory");
                    return -1;
                }
                o->uids = u;
            }
            o->uids[o->nuids++] = v;
        }
    } else {
        o->data = IMAP_D_OTHER;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Public.

void imap_resp_free(imap_resp_t *r)
{
    free(r->caps);
    free(r->uids);
    fetch_free(&r->fetch);
    memset(r, 0, sizeof *r);
}

int imap_parse(const char *buf, size_t len, imap_resp_t *out, char *err, size_t errlen)
{
    rd_t r = { buf, buf + len, NULL };
    tok_t t;
    int rc = -1;
    memset(out, 0, sizeof *out);
    tk_t k = next(&r, &t);
    if (k != T_ATOM) {
        if (k != T_ERR)
            fail(&r, "empty response");
    } else if (t.n == 1 && t.s[0] == '*') {
        out->kind = IMAP_UNTAGGED;
        rc = parse_untagged(&r, out);
    } else if (t.n == 1 && t.s[0] == '+') {
        out->kind = IMAP_CONTINUE;
        const char *p = r.p;
        while (p < r.end && *p == ' ')
            p++;
        size_t n = 0;
        while (p + n < r.end && p[n] != '\r' && p[n] != '\n')
            n++;
        snprintf(out->text, sizeof out->text, "%.*s", (int)n, p);
        rc = 0;
    } else if (t.n < sizeof out->tag) {
        out->kind = IMAP_TAGGED;
        tok_copy(&t, out->tag, sizeof out->tag);
        tok_t w;
        if (next(&r, &w) == T_ATOM && status_word(&w) != IMAP_ST_NONE &&
            status_word(&w) != IMAP_PREAUTH && status_word(&w) != IMAP_BYE) {
            out->status = status_word(&w);
            parse_status_text(r.p, r.end, out);
            rc = 0;
        } else {
            fail(&r, "tagged response without OK, NO or BAD");
        }
    } else {
        fail(&r, "tag too long");
    }
    if (rc < 0) {
        if (err != NULL && errlen > 0)
            snprintf(err, errlen, "%s", r.why ? r.why : "bad response");
        imap_resp_free(out);
        errno = EPROTO;
        return -1;
    }
    return 0;
}

long imap_literal_len(const char *line, size_t len)
{
    if (len > 0 && line[len - 1] == '\n')
        len--;
    if (len > 0 && line[len - 1] == '\r')
        len--;
    if (len == 0 || line[len - 1] != '}')
        return -1;
    size_t i = len - 1;
    size_t digits = 0;
    while (i > 0 && isdigit((unsigned char)line[i - 1])) {
        i--;
        digits++;
    }
    if (digits == 0 || digits > 9 || i == 0 || line[i - 1] != '{')
        return -1;
    long n = 0;
    for (size_t j = 0; j < digits; j++)
        n = n * 10 + (line[i + j] - '0');
    return n;
}

bool imap_has_cap(const char *caps, const char *name)
{
    size_t nl = strlen(name);
    if (caps == NULL || nl == 0)
        return false;
    while (*caps) {
        while (*caps == ' ')
            caps++;
        size_t n = 0;
        while (caps[n] && caps[n] != ' ')
            n++;
        if (n == nl && strncasecmp(caps, name, n) == 0)
            return true;
        caps += n;
    }
    return false;
}

// ---- modified UTF-7 ----

static int b64val(char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == ',')
        return 63;
    return -1;
}

static size_t put_utf8(uint32_t cp, char *o)
{
    if (cp < 0x80) {
        o[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        o[0] = (char)(0xC0 | (cp >> 6));
        o[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        o[0] = (char)(0xE0 | (cp >> 12));
        o[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        o[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    o[0] = (char)(0xF0 | (cp >> 18));
    o[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

long imap_utf7_decode(const char *in, char *out, size_t size)
{
    size_t o = 0;
    if (size == 0)
        return -1;
    while (*in) {
        unsigned char c = (unsigned char)*in;
        if (c != '&') {
            if (c < 0x20 || c > 0x7e)
                return -1;
            if (o + 1 >= size)
                break;
            out[o++] = (char)c;
            in++;
            continue;
        }
        in++;
        if (*in == '-') {
            if (o + 1 >= size)
                break;
            out[o++] = '&';
            in++;
            continue;
        }
        // base64 of UTF-16BE up to '-'
        uint32_t acc = 0;
        int bits = 0;
        uint32_t hi = 0;        // pending high surrogate
        bool have_unit = false;
        uint32_t unit = 0;
        int units = 0;
        bool full = false;
        for (;; in++) {
            if (*in == '-') {
                in++;
                break;
            }
            int v = b64val(*in);
            if (v < 0)
                return -1;
            acc = (acc << 6) | (uint32_t)v;
            bits += 6;
            while (bits >= 8) {
                uint32_t byte = (acc >> (bits - 8)) & 0xFF;
                bits -= 8;
                if (!have_unit) {
                    unit = byte << 8;
                    have_unit = true;
                    continue;
                }
                unit |= byte;
                have_unit = false;
                units++;
                uint32_t cp = unit;
                if (hi) {
                    if (cp < 0xDC00 || cp > 0xDFFF)
                        return -1;
                    cp = 0x10000 + ((hi - 0xD800) << 10) + (cp - 0xDC00);
                    hi = 0;
                } else if (cp >= 0xD800 && cp <= 0xDBFF) {
                    hi = cp;
                    continue;
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return -1;
                }
                if (o + 4 >= size) {
                    full = true;
                    continue;
                }
                o += put_utf8(cp, out + o);
            }
            acc &= (1u << bits) - 1;
        }
        // Leftover bits must be zero padding, and nothing may be half decoded.
        if (units == 0 || have_unit || hi || bits >= 6 || (acc & ((1u << bits) - 1)) != 0)
            return -1;
        if (full)
            break;
    }
    out[o] = '\0';
    return (long)o;
}

// ---- quoting ----

long imap_quote(const char *in, char *out, size_t size, bool *literal)
{
    size_t n = strlen(in);
    bool lit = false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c == '\r' || c == '\n' || c >= 0x80)
            lit = true;
    }
    if (literal != NULL)
        *literal = lit;
    if (lit) {
        int w = snprintf(out, size, "{%zu}\r\n", n);
        if (w < 0 || (size_t)w + n + 1 > size)
            return -1;
        memcpy(out + w, in, n);
        out[(size_t)w + n] = '\0';
        return (long)((size_t)w + n);
    }
    size_t o = 0;
    if (size < 3)
        return -1;
    out[o++] = '"';
    for (size_t i = 0; i < n; i++) {
        if (in[i] == '"' || in[i] == '\\') {
            if (o + 4 > size)
                return -1;
            out[o++] = '\\';
        } else if (o + 3 > size) {
            return -1;
        }
        out[o++] = in[i];
    }
    out[o++] = '"';
    out[o] = '\0';
    return (long)o;
}
