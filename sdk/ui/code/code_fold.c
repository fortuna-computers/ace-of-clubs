// The folded set and the line <-> row mapping of the code editor (9.2.19d).
// A few dozen folds at most: every query walks the sorted list.
#include "code_fold.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

struct code_fold {
    code_range *reg;       // regions, sorted (see code_fold_scan)
    int nreg, capreg;
    code_range *fold;      // folded regions, sorted by start
    int nfold, capfold;
    bool stale;
};

code_fold *code_fold_new(void)
{
    code_fold *f = calloc(1, sizeof *f);
    if (f != NULL)
        f->stale = true;
    return f;
}

void code_fold_free(code_fold *f)
{
    if (f == NULL)
        return;
    free(f->reg);
    free(f->fold);
    free(f);
}

bool code_fold_stale(const code_fold *f)
{
    return f->stale;
}

static bool grow(code_range **a, int *cap, int n)
{
    if (n <= *cap)
        return true;
    int c = *cap > 0 ? *cap : 16;
    while (c < n)
        c *= 2;
    code_range *p = realloc(*a, (size_t)c * sizeof **a);
    if (p == NULL)
        return false;
    *a = p;
    *cap = c;
    return true;
}

static int fold_index(const code_fold *f, int start)
{
    for (int i = 0; i < f->nfold; i++)
        if (f->fold[i].start == start)
            return i;
    return -1;
}

int code_fold_set_regions(code_fold *f, const code_range *r, int n)
{
    if (!grow(&f->reg, &f->capreg, n))
        return -1;
    if (n > 0)
        memcpy(f->reg, r, (size_t)n * sizeof *r);
    f->nreg = n;
    f->stale = false;
    int keep = 0;
    for (int i = 0; i < f->nfold; i++) {
        const code_range *g = code_fold_region_at(f, f->fold[i].start);
        if (g != NULL && g->end == f->fold[i].end)
            f->fold[keep++] = f->fold[i];
    }
    f->nfold = keep;
    return 0;
}

const code_range *code_fold_region_at(const code_fold *f, int line)
{
    int lo = 0, hi = f->nreg;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (f->reg[mid].start < line)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < f->nreg && f->reg[lo].start == line ? &f->reg[lo] : NULL;
}

const code_range *code_fold_region_around(const code_fold *f, int line, bool folded)
{
    const code_range *best = NULL;
    if (folded) {
        for (int i = 0; i < f->nfold; i++)
            if (f->fold[i].start <= line && line <= f->fold[i].end
                && (best == NULL || f->fold[i].start > best->start))
                best = &f->fold[i];
        return best;
    }
    for (int i = 0; i < f->nreg; i++) {
        const code_range *r = &f->reg[i];
        if (r->start > line)
            break;
        // only the outermost region of a start line can be folded
        if (r->end < line || code_fold_region_at(f, r->start) != r || code_fold_is_folded(f, r->start))
            continue;
        if (best == NULL || r->start > best->start)
            best = r;
    }
    return best;
}

bool code_fold_is_folded(const code_fold *f, int start)
{
    return fold_index(f, start) >= 0;
}

int code_fold_count(const code_fold *f)
{
    return f->nfold;
}

int code_fold_set(code_fold *f, int start, bool folded)
{
    const code_range *r = code_fold_region_at(f, start);
    if (r == NULL) {
        errno = ENOENT;
        return -1;
    }
    int k = fold_index(f, start);
    if (!folded) {
        if (k >= 0) {
            memmove(f->fold + k, f->fold + k + 1, (size_t)(f->nfold - k - 1) * sizeof *f->fold);
            f->nfold--;
        }
        return 0;
    }
    if (k >= 0) {
        f->fold[k] = *r;
        return 0;
    }
    if (!grow(&f->fold, &f->capfold, f->nfold + 1)) {
        errno = ENOMEM;
        return -1;
    }
    int at = 0;
    while (at < f->nfold && f->fold[at].start < start)
        at++;
    memmove(f->fold + at + 1, f->fold + at, (size_t)(f->nfold - at) * sizeof *f->fold);
    f->fold[at] = *r;
    f->nfold++;
    return 0;
}

int code_fold_all(code_fold *f, bool folded)
{
    if (!folded) {
        f->nfold = 0;
        return 0;
    }
    if (!grow(&f->fold, &f->capfold, f->nreg))
        return -1;
    int n = 0;
    for (int i = 0; i < f->nreg; i++)
        if (n == 0 || f->fold[n - 1].start != f->reg[i].start)   // outermost per start line
            f->fold[n++] = f->reg[i];
    f->nfold = n;
    return 0;
}

void code_fold_reset(code_fold *f)
{
    f->nfold = 0;
    f->stale = true;
}

void code_fold_changed(code_fold *f, int line, int old_n, int new_n)
{
    f->stale = true;
    int delta = new_n - old_n, keep = 0;
    for (int i = 0; i < f->nfold; i++) {
        code_range r = f->fold[i];
        if (line + old_n <= r.start) {
            r.start += delta;
            r.end += delta;
        } else if (line > r.end) {
            // after it: untouched
        } else if (!(line == r.start && old_n == 1 && new_n == 1)) {
            continue;   // the change reaches its lines: the fold goes
        }
        f->fold[keep++] = r;
    }
    f->nfold = keep;
}

// ---- Mapping ----

// The next maximal run of hidden lines [*lo, *hi], from the sorted folds.
static bool next_hidden(const code_fold *f, int *i, int *lo, int *hi)
{
    if (*i >= f->nfold)
        return false;
    *lo = f->fold[*i].start + 1;
    *hi = f->fold[*i].end;
    (*i)++;
    while (*i < f->nfold && f->fold[*i].start + 1 <= *hi + 1) {
        if (f->fold[*i].end > *hi)
            *hi = f->fold[*i].end;
        (*i)++;
    }
    return true;
}

bool code_fold_hidden(const code_fold *f, int line)
{
    int i = 0, lo, hi;
    while (next_hidden(f, &i, &lo, &hi))
        if (line >= lo && line <= hi)
            return true;
    return false;
}

int code_fold_visible(const code_fold *f, int line)
{
    int i = 0, lo, hi;
    while (next_hidden(f, &i, &lo, &hi))
        if (line >= lo && line <= hi)
            return lo - 1;
    return line;
}

int code_fold_rows(const code_fold *f, int total_lines)
{
    int i = 0, lo, hi, rows = total_lines;
    while (next_hidden(f, &i, &lo, &hi)) {
        if (lo >= total_lines)
            break;
        rows -= (hi < total_lines ? hi : total_lines - 1) - lo + 1;
    }
    return rows;
}

int code_fold_row_of(const code_fold *f, int line)
{
    line = code_fold_visible(f, line);
    int i = 0, lo, hi, row = line;
    while (next_hidden(f, &i, &lo, &hi) && lo < line)
        row -= (hi < line ? hi : line - 1) - lo + 1;
    return row;
}

int code_fold_line_of(const code_fold *f, int row)
{
    int i = 0, lo, hi, line = row;
    while (next_hidden(f, &i, &lo, &hi) && line >= lo)
        line += hi - lo + 1;
    return line;
}

int code_fold_open_line(code_fold *f, int line)
{
    int opened = 0;
    for (int i = 0; i < f->nfold;) {
        if (line > f->fold[i].start && line <= f->fold[i].end) {
            memmove(f->fold + i, f->fold + i + 1, (size_t)(f->nfold - i - 1) * sizeof *f->fold);
            f->nfold--;
            opened++;
        } else {
            i++;
        }
    }
    return opened;
}
