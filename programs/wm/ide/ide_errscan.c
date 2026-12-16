// ide_errscan.c -- locate a Lua or Teal error in program output. See ide_errscan.h.
#include "ide_errscan.h"
#include "ide_util.h"             // IDE_PATH_MAX

#include <stdlib.h>
#include <string.h>

#define LINE_MAX_BYTES 512

struct ide_errscan {
    char line[LINE_MAX_BYTES];
    int len;
    int esc;                      // 0 text, 1 after ESC, 2 inside ESC [ ...
    int found, locked;            // locked: a "lua: " line decided it
    char path[IDE_PATH_MAX];
    int lineno, col;
};

ide_errscan *ide_errscan_new(void)
{
    ide_errscan *s = calloc(1, sizeof *s);
    return s;
}

void ide_errscan_free(ide_errscan *s) { free(s); }

void ide_errscan_reset(ide_errscan *s) { memset(s, 0, sizeof *s); }

int ide_errscan_result(const ide_errscan *s, const char **path, int *line, int *col)
{
    if (!s->found) return 0;
    *path = s->path;
    *line = s->lineno;
    *col = s->col;
    return 1;
}

static int blank(char c) { return c == ' ' || c == '\t'; }

// Digits at ln[*d], then ':': their value (capped), *d moved past the ':'. -1: not there.
static int number_colon(const char *ln, int len, int *d)
{
    int i = *d, num = 0;
    while (i < len && ln[i] >= '0' && ln[i] <= '9') {
        if (num < 100000000) num = num * 10 + (ln[i] - '0');
        i++;
    }
    if (i == *d || i >= len || ln[i] != ':') return -1;
    *d = i + 1;
    return num;
}

// Look for "<path>.lua:<digits>:" or "<path>.tl:<digits>:" in the line, with an optional
// "<digits>:" column after (tl's "file.tl:3:5: msg"); the first match.
// The search starts at offset from; *start gets where the path begins.
static int find_from(const char *ln, int len, int from, char *path, int *lineno, int *col,
                     int *start)
{
    static const char *const ext[] = { ".lua:", ".tl:" };
    for (int p = from; p < len; p++) {
        for (int e = 0; e < 2; e++) {
            int el = (int)strlen(ext[e]);
            if (p + el > len || memcmp(ln + p, ext[e], (size_t)el)) continue;
            int end = p + el - 1;              // the ':' after the path
            int d = end + 1;
            int num = number_colon(ln, len, &d);
            if (num < 0) continue;
            int st = p;
            while (st > 0 && !blank(ln[st - 1])) st--;
            if (ln[st] == '[' || end - st >= IDE_PATH_MAX) continue;
            memcpy(path, ln + st, (size_t)(end - st));
            path[end - st] = 0;
            *lineno = num;
            *col = number_colon(ln, len, &d);  // -1 when absent
            *start = st;
            return 1;
        }
    }
    return 0;
}

static int find_in_line(const char *ln, int len, char *path, int *lineno, int *col)
{
    int start;
    return find_from(ln, len, 0, path, lineno, col, &start);
}

int ide_errscan_line(const char *line, size_t len, int col, char *path, size_t path_max,
                     int *lineno, int *colno)
{
    if (len > LINE_MAX_BYTES) len = LINE_MAX_BYTES;
    int best = 0, from = 0;
    char p[IDE_PATH_MAX], bp[IDE_PATH_MAX];
    int l, c, st;
    while (from < (int)len && find_from(line, (int)len, from, p, &l, &c, &st)) {
        if (st > col) break;                  // this one and the rest are right of the click
        strcpy(bp, p);
        *lineno = l;
        *colno = c;
        best = 1;
        from = st + 1;                        // the scan can't match the same path twice
        while (from < (int)len && !blank(line[from])) from++;   // past this path token
    }
    if (!best || strlen(bp) >= path_max) return 0;
    strcpy(path, bp);
    return 1;
}

static void end_line(ide_errscan *s)
{
    if (!s->locked) {
        char path[IDE_PATH_MAX];
        int num, col;
        if (find_in_line(s->line, s->len, path, &num, &col)) {
            int is_lua = s->len >= 5 && !memcmp(s->line, "lua: ", 5);
            if (is_lua || !s->found) {
                strcpy(s->path, path);
                s->lineno = num;
                s->col = col;
                s->found = 1;
                s->locked = is_lua;
            }
        }
    }
    s->len = 0;
}

void ide_errscan_feed(ide_errscan *s, const void *bytes, size_t n)
{
    const unsigned char *b = bytes;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = b[i];
        if (s->esc == 1) {
            if (c == '[') { s->esc = 2; continue; }
            s->esc = 0;                                // a lone ESC: drop it, keep the byte
        } else if (s->esc == 2) {
            if (c >= 0x40 && c <= 0x7e) s->esc = 0;    // final byte
            continue;
        }
        if (c == 0x1b) { s->esc = 1; continue; }
        if (c == '\n') { end_line(s); continue; }
        if (s->len < LINE_MAX_BYTES) s->line[s->len++] = (char)c;   // the rest is ignored
    }
}
