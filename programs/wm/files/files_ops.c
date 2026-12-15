// files_ops.c: see files_ops.h.
#include "files_ops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "files_path.h"

#define SCAN_BATCH 16   // folders or files looked at in one scan step

// One file or folder of the plan. Entries are in pre-order (a folder before
// its contents), so a subtree is the run of following entries that are deeper.
typedef struct {
    char *src;
    char *dst;          // NULL for a delete
    int depth;          // 0 for the sources themselves
    bool is_dir;
    bool skipped;       // answered Skip (or inside a skipped folder)
    long long size;     // bytes (a delete counts 1)
} entry;

typedef struct {        // a path still to be looked at by the scan
    char *src, *dst;
    int depth;
} todo;

typedef enum { P_SCAN, P_NEXT, P_COPY, P_DELETE } phase;

struct fj_job {
    fj_kind kind;
    char **srcs;
    int nsrcs;
    char dest[FP_PATH_MAX];

    fj_state state;     // FJ_MORE while running, else the terminal state (or FJ_ASK)
    phase ph;
    bool cancel;
    bool started;       // the scan has queued the sources
    int err;
    char err_path[FP_PATH_MAX];

    entry *ents;
    int nent, capent;
    todo *stack;
    int nstack, capstack;

    long long done, total;
    const char *current;

    int t_next;         // first entry of the next source
    int lo, hi, cur;    // the current source: entries [lo, hi); cursor
    int approved;       // entry the user answered Replace for
    int pending;        // entry of the open question
    bool kept;          // the current source had skips: its folders may stay

    int in, out;        // fds of the file being copied, -1 when closed
    bool partial;       // the destination file exists and is incomplete
    char *buf;
};

static void fail(fj_job *j, int err, const char *path)
{
    j->err = err;
    snprintf(j->err_path, sizeof j->err_path, "%s", path ? path : "");
    j->state = FJ_FAILED;
}

// Closes the open file and removes the partial destination.
static void close_file(fj_job *j, bool remove_partial)
{
    if (j->in >= 0)
        close(j->in);
    if (j->out >= 0)
        close(j->out);
    j->in = j->out = -1;
    if (remove_partial && j->partial)
        unlink(j->ents[j->cur].dst);
    j->partial = false;
}

static bool exists_cb(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static char *xstrdup(const char *s)
{
    return strdup(s);
}

static bool push_entry(fj_job *j, const todo *t, bool is_dir, long long size)
{
    if (j->nent == j->capent) {
        int nc = j->capent ? j->capent * 2 : 16;
        entry *p = realloc(j->ents, (size_t)nc * sizeof *p);
        if (!p)
            return false;
        j->ents = p;
        j->capent = nc;
    }
    entry *e = &j->ents[j->nent++];
    *e = (entry){ .src = t->src, .dst = t->dst, .depth = t->depth, .is_dir = is_dir, .size = size };
    return true;
}

static bool push_todo(fj_job *j, char *src, char *dst, int depth)
{
    if (j->nstack == j->capstack) {
        int nc = j->capstack ? j->capstack * 2 : 16;
        todo *p = realloc(j->stack, (size_t)nc * sizeof *p);
        if (!p)
            return false;
        j->stack = p;
        j->capstack = nc;
    }
    j->stack[j->nstack++] = (todo){ src, dst, depth };
    return true;
}

static const char *base_of(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// Reads the names of a folder into memory and closes it again.
static int read_names(const char *path, char ***names, int *n)
{
    DIR *d = opendir(path);
    if (!d)
        return errno;
    char **v = NULL;
    int cnt = 0, cap = 0, err = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        if (cnt == cap) {
            cap = cap ? cap * 2 : 16;
            char **p = realloc(v, (size_t)cap * sizeof *p);
            if (!p) {
                err = ENOMEM;
                break;
            }
            v = p;
        }
        if (!(v[cnt] = xstrdup(de->d_name))) {
            err = ENOMEM;
            break;
        }
        cnt++;
    }
    closedir(d);
    if (err) {
        for (int i = 0; i < cnt; i++)
            free(v[i]);
        free(v);
        return err;
    }
    qsort(v, (size_t)cnt, sizeof *v, cmp_names);
    *names = v;
    *n = cnt;
    return 0;
}

// Looks at one path of the stack: adds its entry and, for a folder, the
// children to the stack (in reverse, so they pop in name order).
static void scan_one(fj_job *j)
{
    todo t = j->stack[--j->nstack];
    j->current = t.src;
    struct stat st;
    if (stat(t.src, &st) < 0) {
        int e = errno;
        fail(j, e, t.src);
        free(t.src);
        free(t.dst);
        return;
    }
    bool is_dir = S_ISDIR(st.st_mode);
    bool del = j->kind == FJ_DELETE;
    long long size = del ? 1 : (is_dir ? 0 : (long long)st.st_size);

    if (t.depth == 0 && is_dir && !del && fp_inside(t.src, j->dest)) {
        fail(j, EINVAL, t.src);   // a folder into itself
        free(t.src);
        free(t.dst);
        return;
    }
    if (!push_entry(j, &t, is_dir, size)) {
        fail(j, ENOMEM, t.src);
        free(t.src);
        free(t.dst);
        return;
    }
    j->total += size;
    if (!is_dir)
        return;

    char **names = NULL;
    int n = 0;
    int e = read_names(t.src, &names, &n);
    if (e) {
        fail(j, e, t.src);
        return;
    }
    for (int i = n - 1; i >= 0 && j->state == FJ_MORE; i--) {
        char cs[FP_PATH_MAX], cd[FP_PATH_MAX];
        if (fp_join(cs, sizeof cs, t.src, names[i]) < 0 ||
            (!del && fp_join(cd, sizeof cd, j->ents[j->nent - 1].dst, names[i]) < 0)) {
            fail(j, ENAMETOOLONG, t.src);
            break;
        }
        char *s = xstrdup(cs), *d = del ? NULL : xstrdup(cd);
        if (!s || (!del && !d) || !push_todo(j, s, d, t.depth + 1)) {
            free(s);
            free(d);
            fail(j, ENOMEM, t.src);
            break;
        }
    }
    for (int i = 0; i < n; i++)
        free(names[i]);
    free(names);
}

// The destination of source i, as a fresh string; NULL with the failure set.
static char *dest_of(fj_job *j, const char *src)
{
    const char *name = base_of(src);
    char path[FP_PATH_MAX], name2[FP_NAME_MAX + 16];
    if (src[0] != '/' || !fp_valid_name(name)) {
        fail(j, EINVAL, src);
        return NULL;
    }
    if (j->kind == FJ_COPY) {
        char parent[FP_PATH_MAX];
        if (fp_parent(parent, sizeof parent, src) == 0 && strcmp(parent, j->dest) == 0) {
            if (fp_copy_name(name2, sizeof name2, j->dest, name, exists_cb) < 0) {
                fail(j, errno, src);
                return NULL;
            }
            name = name2;
        }
    }
    if (fp_join(path, sizeof path, j->dest, name) < 0) {
        fail(j, errno, src);
        return NULL;
    }
    char *d = xstrdup(path);
    if (!d)
        fail(j, ENOMEM, src);
    return d;
}

static void scan_start(fj_job *j)
{
    for (int i = j->nsrcs - 1; i >= 0 && j->state == FJ_MORE; i--) {
        char *s = xstrdup(j->srcs[i]);
        char *d = NULL;
        if (!s) {
            fail(j, ENOMEM, j->srcs[i]);
            return;
        }
        if (j->kind != FJ_DELETE && !(d = dest_of(j, s))) {
            free(s);
            return;
        }
        if (!push_todo(j, s, d, 0)) {
            free(s);
            free(d);
            fail(j, ENOMEM, j->srcs[i]);
        }
    }
}

// Entries [i, end) of the subtree rooted at i.
static int subtree_end(const fj_job *j, int i)
{
    int e = i + 1;
    while (e < j->nent && j->ents[e].depth > j->ents[i].depth)
        e++;
    return e;
}

static void mark_skipped(fj_job *j, int i)
{
    int e = subtree_end(j, i);
    for (int k = i; k < e; k++) {
        j->ents[k].skipped = true;
        j->done += j->ents[k].size;
    }
    j->kept = true;
}

// True when the question has to be asked for entry i (the destination exists
// and the user has not yet approved it). Nested folders merge without asking.
static bool needs_ask(const fj_job *j, int i)
{
    const entry *e = &j->ents[i];
    struct stat st;
    if (stat(e->dst, &st) < 0)
        return false;
    if (j->approved == i)
        return false;
    if (e->is_dir && e->depth > 0 && S_ISDIR(st.st_mode))
        return false;
    return true;
}

static void ask(fj_job *j, int i)
{
    j->pending = i;
    j->state = FJ_ASK;
}

// Copies the chunk of the entry under the cursor (a file). Returns false when
// the job failed.
static bool copy_chunk(fj_job *j)
{
    entry *e = &j->ents[j->cur];
    if (j->in < 0) {
        struct stat st;
        if (stat(e->dst, &st) == 0 && S_ISDIR(st.st_mode)) {
            fail(j, EISDIR, e->dst);
            return false;
        }
        j->in = open(e->src, O_RDONLY);
        if (j->in < 0) {
            fail(j, errno, e->src);
            return false;
        }
        // A copied program stays executable (the create mode sets the bit, 16.7).
        struct stat sst;
        mode_t exec_bits = fstat(j->in, &sst) == 0 ? (sst.st_mode & 0111) : 0;
        j->out = open(e->dst, O_WRONLY | O_CREAT | O_TRUNC, 0666 | exec_bits);
        if (j->out < 0) {
            int err = errno;
            close_file(j, false);
            fail(j, err, e->dst);
            return false;
        }
        j->partial = true;
    }
    ssize_t r = read(j->in, j->buf, FJ_STEP);
    if (r < 0) {
        int err = errno;
        close_file(j, true);
        fail(j, err, e->src);
        return false;
    }
    for (ssize_t off = 0; off < r;) {
        ssize_t w = write(j->out, j->buf + off, (size_t)(r - off));
        if (w <= 0) {
            int err = w < 0 ? errno : ENOSPC;
            close_file(j, true);
            fail(j, err, e->dst);
            return false;
        }
        off += w;
    }
    j->done += r;
    if (r < FJ_STEP) {   // short read: end of file
        if (close(j->out) < 0) {
            int err = errno;
            j->out = -1;
            close_file(j, true);
            fail(j, err, e->dst);
            return false;
        }
        j->out = -1;
        j->partial = false;
        close_file(j, false);
        j->cur++;
    }
    return true;
}

// One folder entry of a copy: make it (merging into an existing one).
static bool make_dir(fj_job *j)
{
    entry *e = &j->ents[j->cur];
    struct stat st;
    if (stat(e->dst, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            j->cur++;
            return true;
        }
        if (unlink(e->dst) < 0) {
            fail(j, errno, e->dst);
            return false;
        }
    }
    if (mkdir(e->dst, 0777) < 0) {
        fail(j, errno, e->dst);
        return false;
    }
    j->cur++;
    return true;
}

// Rename of a whole source. Returns 1 renamed, 0 to fall back to copying,
// -1 failed (set).
static int try_rename(fj_job *j, const entry *top)
{
    struct stat st;
    if (stat(top->dst, &st) == 0 && top->is_dir && S_ISDIR(st.st_mode))
        return 0;   // merge: rename would fail on a full folder
    if (strcmp(top->src, top->dst) == 0)
        return 1;
    if (rename(top->src, top->dst) == 0)
        return 1;
    if (errno == EXDEV)
        return 0;
    fail(j, errno, top->src);
    return -1;
}

static fj_state work_step(fj_job *j)
{
    for (;;) {
        switch (j->ph) {
        case P_NEXT: {
            if (j->t_next >= j->nent) {
                j->state = FJ_DONE;
                return FJ_DONE;
            }
            int t = j->t_next;
            entry *top = &j->ents[t];
            int end = subtree_end(j, t);
            j->current = top->src;
            j->lo = t;
            j->hi = end;
            j->kept = false;
            if (top->skipped) {
                j->t_next = end;
                continue;
            }
            if (j->kind == FJ_DELETE) {
                j->t_next = end;
                j->cur = end - 1;
                j->ph = P_DELETE;
                continue;
            }
            if (j->kind != FJ_COPY && strcmp(top->src, top->dst) == 0) {
                j->t_next = end;   // moving onto itself: nothing to do
                continue;
            }
            if (needs_ask(j, t)) {
                ask(j, t);
                return FJ_ASK;
            }
            if (j->kind == FJ_MOVE_RENAME) {
                int r = try_rename(j, top);
                if (r < 0)
                    return FJ_FAILED;
                if (r > 0) {
                    for (int k = t; k < end; k++)
                        j->done += j->ents[k].size;
                    j->t_next = end;
                    return FJ_MORE;
                }
            }
            j->t_next = end;
            j->cur = t;
            j->ph = P_COPY;
            continue;
        }
        case P_COPY: {
            if (j->cur >= j->hi) {
                if (j->kind == FJ_COPY) {
                    j->ph = P_NEXT;
                } else {
                    j->cur = j->hi - 1;
                    j->ph = P_DELETE;
                }
                continue;
            }
            entry *e = &j->ents[j->cur];
            if (e->skipped) {
                j->cur++;
                continue;
            }
            j->current = e->src;
            if (j->in < 0 && needs_ask(j, j->cur)) {
                ask(j, j->cur);
                return FJ_ASK;
            }
            bool ok = e->is_dir ? make_dir(j) : copy_chunk(j);
            return ok ? FJ_MORE : FJ_FAILED;
        }
        case P_DELETE: {
            if (j->cur < j->lo) {
                j->ph = P_NEXT;
                continue;
            }
            entry *e = &j->ents[j->cur--];
            if (e->skipped)
                continue;
            j->current = e->src;
            int rc = e->is_dir ? rmdir(e->src) : unlink(e->src);
            if (rc < 0 && !(e->is_dir && j->kept && (errno == ENOTEMPTY || errno == EEXIST))) {
                fail(j, errno, e->src);
                return FJ_FAILED;
            }
            if (j->kind == FJ_DELETE)
                j->done += e->size;
            return FJ_MORE;
        }
        default:
            return FJ_FAILED;
        }
    }
}

fj_job *fj_new(fj_kind kind, const char *const *srcs, int n, const char *dest)
{
    if ((int)kind < FJ_COPY || kind > FJ_DELETE || !srcs || n <= 0 ||
        (kind != FJ_DELETE && (!dest || dest[0] != '/'))) {
        errno = EINVAL;
        return NULL;
    }
    fj_job *j = calloc(1, sizeof *j);
    if (!j) {
        errno = ENOMEM;
        return NULL;
    }
    j->kind = kind;
    j->in = j->out = -1;
    j->approved = j->pending = -1;
    j->state = FJ_MORE;
    j->ph = P_SCAN;
    j->buf = malloc(FJ_STEP);
    j->srcs = calloc((size_t)n, sizeof *j->srcs);
    if (!j->buf || !j->srcs) {
        fj_free(j);
        errno = ENOMEM;
        return NULL;
    }
    if (dest) {
        size_t dl = strlen(dest);
        while (dl > 1 && dest[dl - 1] == '/')
            dl--;
        if (dl >= sizeof j->dest) {
            fj_free(j);
            errno = ENAMETOOLONG;
            return NULL;
        }
        memcpy(j->dest, dest, dl);
    }
    for (; j->nsrcs < n; j->nsrcs++) {
        if (!(j->srcs[j->nsrcs] = xstrdup(srcs[j->nsrcs]))) {
            fj_free(j);
            errno = ENOMEM;
            return NULL;
        }
    }
    return j;
}

fj_state fj_step(fj_job *j)
{
    if (j->state == FJ_DONE || j->state == FJ_FAILED || j->state == FJ_CANCELLED)
        return j->state;
    if (j->cancel) {
        close_file(j, true);
        j->state = FJ_CANCELLED;
        return j->state;
    }
    if (j->state == FJ_ASK)
        return FJ_ASK;

    if (j->ph == P_SCAN) {
        if (!j->started) {
            j->started = true;
            scan_start(j);
        }
        for (int i = 0; i < SCAN_BATCH && j->nstack > 0 && j->state == FJ_MORE; i++)
            scan_one(j);
        if (j->state == FJ_MORE && j->nstack == 0)
            j->ph = P_NEXT;
        return j->state;
    }
    fj_state s = work_step(j);
    if (s != FJ_ASK && s != FJ_MORE)
        j->state = s;
    return j->state;
}

const char *fj_clash(const fj_job *j)
{
    return (j->state == FJ_ASK && j->pending >= 0) ? j->ents[j->pending].dst : NULL;
}

void fj_answer(fj_job *j, fj_reply r)
{
    if (j->state != FJ_ASK)
        return;
    j->state = FJ_MORE;
    switch (r) {
    case FJ_REPLACE:
        j->approved = j->pending;
        break;
    case FJ_SKIP:
        mark_skipped(j, j->pending);
        break;
    case FJ_STOP:
        j->cancel = true;
        break;
    }
    j->pending = -1;
}

void fj_cancel(fj_job *j)
{
    j->cancel = true;
    if (j->state == FJ_ASK)
        j->state = FJ_MORE;
}

void fj_progress(const fj_job *j, long long *done, long long *total, const char **current)
{
    if (done)
        *done = j->done;
    if (total)
        *total = j->ph == P_SCAN ? 0 : j->total;
    if (current)
        *current = j->current;
}

int fj_error(const fj_job *j, const char **path)
{
    if (path)
        *path = j->err_path[0] ? j->err_path : NULL;
    return j->state == FJ_FAILED ? j->err : 0;
}

void fj_free(fj_job *j)
{
    if (!j)
        return;
    close_file(j, false);
    for (int i = 0; i < j->nent; i++) {
        free(j->ents[i].src);
        free(j->ents[i].dst);
    }
    free(j->ents);
    for (int i = 0; i < j->nstack; i++) {
        free(j->stack[i].src);
        free(j->stack[i].dst);
    }
    free(j->stack);
    for (int i = 0; i < j->nsrcs; i++)
        free(j->srcs[i]);
    free(j->srcs);
    free(j->buf);
    free(j);
}
