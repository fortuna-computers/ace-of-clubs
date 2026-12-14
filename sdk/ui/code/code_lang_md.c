// Markdown scanner for the code editor's highlighting (9.2.19b): what the
// source looks like with colors, not a renderer. Headings, fenced blocks,
// code spans, emphasis, links, list and quote markers.
//
// State: 0 plain; otherwise bit 0 set: inside a fenced block, bit 1 the fence
// character (0 ` 1 ~), bits 2-7 the fence's length (3-63).
#include "code_syntax.h"

#include <ctype.h>
#include <string.h>

#define FENCE 1
#define FENCE_TILDE 2
#define FENCE_LEN(st) (((st) >> 2) & 63)

static bool blank(char c)
{
    return c == ' ' || c == '\t';
}

static bool word_char(char c)
{
    return isalnum((unsigned char)c);
}

// The length of the run of c at s[i].
static size_t run(const char *s, size_t len, size_t i, char c)
{
    size_t j = i;
    while (j < len && s[j] == c)
        j++;
    return j - i;
}

static bool only_blanks(const char *s, size_t len, size_t i)
{
    for (; i < len; i++)
        if (!blank(s[i]))
            return false;
    return true;
}

// Inline spans in s[from, len).
static void inline_spans(const char *s, size_t len, size_t from, code_span *sp, int *n, int max)
{
    size_t i = from;
    while (i < len) {
        char c = s[i];
        if (c == '\\') {
            i += 2;
        } else if (c == '`') {
            size_t k = run(s, len, i, '`'), j = i + k;
            size_t close = 0;
            for (size_t p = j; p < len;) {
                if (s[p] != '`') {
                    p++;
                    continue;
                }
                size_t r = run(s, len, p, '`');
                if (r == k) {
                    close = p + r;
                    break;
                }
                p += r;
            }
            if (close > 0) {
                code_span_add(sp, n, max, (int)i, (int)(close - i), UI_CODE_CODE);
                i = close;
            } else {
                i = j;
            }
        } else if (c == '*' || c == '_') {
            size_t k = run(s, len, i, c), j = i + k;
            bool opens = k <= 3 && j < len && !blank(s[j]) && s[j] != c
                         && !(c == '_' && i > from && word_char(s[i - 1]));
            size_t close = 0;
            for (size_t p = j; opens && p < len;) {
                if (s[p] != c) {
                    p++;
                    continue;
                }
                size_t r = run(s, len, p, c);
                bool after_ok = c == '*' || p + r >= len || !word_char(s[p + r]);
                if (r == k && !blank(s[p - 1]) && after_ok) {
                    close = p + r;
                    break;
                }
                p += r;
            }
            if (close > 0) {
                code_span_add(sp, n, max, (int)i, (int)(close - i), UI_CODE_EMPHASIS);
                i = close;
            } else {
                i = j;
            }
        } else if (c == '[') {
            size_t p = i + 1;
            while (p < len && s[p] != ']')
                p++;
            if (p + 1 < len && s[p + 1] == '(') {
                size_t q = p + 2;
                while (q < len && s[q] != ')')
                    q++;
                if (q < len) {
                    code_span_add(sp, n, max, (int)i, (int)(q + 1 - i), UI_CODE_LINK);
                    i = q + 1;
                    continue;
                }
            }
            i++;
        } else if (c == '<') {
            size_t p = i + 1;
            bool url = false;
            while (p < len && s[p] != '>' && !blank(s[p])) {
                url = url || s[p] == ':' || s[p] == '@';
                p++;
            }
            if (p < len && s[p] == '>' && url && p > i + 1) {
                code_span_add(sp, n, max, (int)i, (int)(p + 1 - i), UI_CODE_LINK);
                i = p + 1;
            } else {
                i++;
            }
        } else {
            i++;
        }
    }
}

// The list or quote markers at the start of a line (after up to 3 blanks);
// returns where the text after them starts.
static size_t markers(const char *s, size_t len, size_t i, code_span *sp, int *n, int max)
{
    for (;;) {
        size_t j = i;
        while (j < len && blank(s[j]))
            j++;
        size_t end = 0;
        if (j < len && s[j] == '>') {
            end = j + 1;
        } else if (j + 1 < len && strchr("-*+", s[j]) != NULL && blank(s[j + 1])) {
            end = j + 1;
        } else if (j < len && isdigit((unsigned char)s[j])) {
            size_t d = j;
            while (d < len && isdigit((unsigned char)s[d]))
                d++;
            if (d - j <= 9 && d + 1 < len && (s[d] == '.' || s[d] == ')') && blank(s[d + 1]))
                end = d + 1;
        }
        if (end == 0)
            return i;
        code_span_add(sp, n, max, (int)j, (int)(end - j), UI_CODE_OPERATOR);
        i = end;
        if (s[j] != '>')
            return i;   // a list marker: the text follows
    }
}

static uint16_t scan(const char *s, size_t len, uint16_t in, code_span *sp, int *n, int max)
{
    *n = 0;
    size_t lead = 0;
    while (lead < len && lead < 3 && s[lead] == ' ')
        lead++;
    if (in & FENCE) {
        char fc = in & FENCE_TILDE ? '~' : '`';
        size_t r = lead < len && s[lead] == fc ? run(s, len, lead, fc) : 0;
        code_span_add(sp, n, max, 0, (int)len, UI_CODE_CODE);
        if (r >= (size_t)FENCE_LEN(in) && only_blanks(s, len, lead + r))
            return 0;
        return in;
    }
    if (lead < len && (s[lead] == '`' || s[lead] == '~')) {
        char fc = s[lead];
        size_t r = run(s, len, lead, fc);
        if (r >= 3 && (fc == '~' || memchr(s + lead + r, '`', len - lead - r) == NULL)) {
            code_span_add(sp, n, max, 0, (int)len, UI_CODE_CODE);
            return (uint16_t)(FENCE | (fc == '~' ? FENCE_TILDE : 0) | (r > 63 ? 63 : r) << 2);
        }
    }
    if (lead < len && s[lead] == '#') {
        size_t r = run(s, len, lead, '#');
        if (r <= 6 && (lead + r >= len || blank(s[lead + r]))) {
            code_span_add(sp, n, max, (int)lead, (int)(len - lead), UI_CODE_HEADING);
            return 0;
        }
    }
    if (lead < len && (s[lead] == '=' || s[lead] == '-')) {
        size_t r = run(s, len, lead, s[lead]);
        if (r >= 3 && only_blanks(s, len, lead + r)) {
            code_span_add(sp, n, max, (int)lead, (int)(len - lead), UI_CODE_HEADING);
            return 0;
        }
    }
    size_t from = markers(s, len, 0, sp, n, max);
    inline_spans(s, len, from, sp, n, max);
    return 0;
}

const code_lang code_lang_md = { "markdown", NULL, scan };
