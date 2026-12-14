// ide_errscan.c -- locate a Lua error in program output. See ide_errscan.h.
#include "ide_errscan.h"
#include "ide_project.h"          // IDE_PATH_MAX

#include <stdlib.h>
#include <string.h>

#define LINE_MAX_BYTES 512

struct ide_errscan {
    char line[LINE_MAX_BYTES];
    int len;
    int esc;                      // 0 text, 1 after ESC, 2 inside ESC [ ...
    int found, locked;            // locked: a "lua: " line decided it
    char path[IDE_PATH_MAX];
    int lineno;
};

ide_errscan *ide_errscan_new(void)
{
    ide_errscan *s = calloc(1, sizeof *s);
    return s;
}

void ide_errscan_free(ide_errscan *s) { free(s); }

void ide_errscan_reset(ide_errscan *s) { memset(s, 0, sizeof *s); }

int ide_errscan_result(const ide_errscan *s, const char **path, int *line)
{
    if (!s->found) return 0;
    *path = s->path;
    *line = s->lineno;
    return 1;
}

static int blank(char c) { return c == ' ' || c == '\t'; }

// Look for "<path>.lua:<digits>:" in the line; the first match.
static int find_in_line(const char *ln, int len, char *path, int *lineno)
{
    for (int p = 0; p + 5 <= len; p++) {
        if (memcmp(ln + p, ".lua:", 5)) continue;
        int d = p + 5, num = 0, nd = 0;
        while (d < len && ln[d] >= '0' && ln[d] <= '9') {
            if (num < 100000000) num = num * 10 + (ln[d] - '0');
            d++; nd++;
        }
        if (!nd || d >= len || ln[d] != ':') continue;
        int st = p;
        while (st > 0 && !blank(ln[st - 1])) st--;
        if (ln[st] == '[' || p + 4 - st >= IDE_PATH_MAX) continue;
        memcpy(path, ln + st, (size_t)(p + 4 - st));
        path[p + 4 - st] = 0;
        *lineno = num;
        return 1;
    }
    return 0;
}

static void end_line(ide_errscan *s)
{
    if (!s->locked) {
        char path[IDE_PATH_MAX];
        int num;
        if (find_in_line(s->line, s->len, path, &num)) {
            int is_lua = s->len >= 5 && !memcmp(s->line, "lua: ", 5);
            if (is_lua || !s->found) {
                strcpy(s->path, path);
                s->lineno = num;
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
