// gemini: text/gemini line classifier.
#include "gemini_text.h"

#include <string.h>

static int blank(char c)
{
    return c == ' ' || c == '\t';
}

int gemini_text_next(gt_state *st, const char **p, const char *end, gt_line *out)
{
    if (*p >= end)
        return 0;
    const char *s = *p;
    const char *nl = memchr(s, '\n', (size_t)(end - s));
    const char *e = nl != NULL ? nl : end;
    *p = nl != NULL ? nl + 1 : end;
    if (e > s && e[-1] == '\r')
        e--;

    out->url = NULL;
    out->url_len = 0;
    out->text = s;
    out->text_len = (size_t)(e - s);

    int fence = e - s >= 3 && memcmp(s, "```", 3) == 0;
    if (fence) {
        out->kind = st->pre ? GT_PRE_END : GT_PRE_START;
        st->pre = !st->pre;
        out->text = s + 3;
        out->text_len = (size_t)(e - s) - 3;
        if (out->kind == GT_PRE_END)
            out->text_len = 0;
        return 1;
    }
    if (st->pre) {
        out->kind = GT_PRE;
        return 1;
    }
    if (e - s >= 2 && s[0] == '=' && s[1] == '>') {
        const char *u = s + 2;
        while (u < e && blank(*u))
            u++;
        if (u < e) {
            const char *ue = u;
            while (ue < e && !blank(*ue))
                ue++;
            const char *t = ue;
            while (t < e && blank(*t))
                t++;
            out->kind = GT_LINK;
            out->url = u;
            out->url_len = (size_t)(ue - u);
            out->text = t;
            out->text_len = (size_t)(e - t);
            return 1;
        }
        out->kind = GT_TEXT;
        return 1;
    }
    if (s < e && s[0] == '#') {
        const char *t = s;
        int level = 0;
        while (t < e && *t == '#' && level < 3) {
            t++;
            level++;
        }
        while (t < e && blank(*t))
            t++;
        out->kind = level == 1 ? GT_H1 : level == 2 ? GT_H2 : GT_H3;
        out->text = t;
        out->text_len = (size_t)(e - t);
        return 1;
    }
    if (e - s >= 2 && s[0] == '*' && s[1] == ' ') {
        out->kind = GT_ITEM;
        out->text = s + 2;
        out->text_len = (size_t)(e - s) - 2;
        return 1;
    }
    if (s < e && s[0] == '>') {
        const char *t = s + 1;
        while (t < e && blank(*t))
            t++;
        out->kind = GT_QUOTE;
        out->text = t;
        out->text_len = (size_t)(e - t);
        return 1;
    }
    out->kind = GT_TEXT;
    return 1;
}
