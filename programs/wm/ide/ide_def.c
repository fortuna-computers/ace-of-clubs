// ide_def.c -- Go to Definition (task 5.4g3): Ctrl+click, F12 and Edit > Go to Definition.
// The answer comes from /sys/lualib/tl_refs.lua (tl's type checker: scopes, requires, record
// fields) run on the file, with its lines cached per file; when the helper fails or knows
// nothing at the position, from a text scan (ide_defscan.c). The helper runs in the
// background on a pipe the UI loop watches, one at a time; the click is finished when it ends.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ide.h"
#include "ide_defs.h"
#include "ide_defscan.h"

#define HELPER "/sys/lualib/tl_refs.lua"
#define CACHE_MAX 16                // files kept; the oldest goes first
#define OUT_MAX (4 << 20)           // the helper's output: more is a failure
#define HELPER_TIMEOUT_MS 60000
#define NOTE_MS 4000
#define SCAN_FILES_MAX 4000         // the fallback's project walk
#define SCAN_DEPTH_MAX 8
#define SCAN_FILE_MAX (1 << 20)

typedef struct {
    char path[IDE_PATH_MAX];        // the file (absolute) the lines are for
    ide_defs defs;
    bool ok;                        // the helper succeeded (else defs is empty: use the scan)
} entry;

static struct {
    entry cache[CACHE_MAX];
    int ncache;
    pid_t pid;                      // the helper, or -1
    int fd, watch, timer;           // its pipe, the watch and the timeout timer
    char file[IDE_PATH_MAX];        // the file it runs on
    char *out;
    size_t n, cap;
    bool stale;                     // a save happened while it ran: don't keep its answer
    bool want;                      // the latest request, waiting for a helper
    char want_file[IDE_PATH_MAX];
    ui_code_pos want_pos;
    char note[96];                  // shown in the status bar
    int note_timer;
} d = { .pid = -1, .fd = -1, .watch = -1, .timer = -1, .note_timer = -1 };

// ---- The status note --------------------------------------------------------------------------

static void note_clear_cb(int id, void *user)
{
    (void)id; (void)user;
    d.note_timer = -1;
    d.note[0] = '\0';
    ide_refresh();
}

// timed: gone after NOTE_MS (else it stays until note(NULL)).
static void note(bool timed, const char *fmt, ...)
{
    if (d.note_timer >= 0) {
        ui_timer_cancel(d.note_timer);
        d.note_timer = -1;
    }
    d.note[0] = '\0';
    if (fmt != NULL) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(d.note, sizeof d.note, fmt, ap);
        va_end(ap);
        if (timed)
            d.note_timer = ui_timer(NOTE_MS, false, note_clear_cb, NULL);
    }
    ide_refresh();
}

const char *ide_def_status(void)
{
    return d.note[0] != '\0' ? d.note : NULL;
}

// ---- The cache --------------------------------------------------------------------------------

static entry *cache_find(const char *path)
{
    for (int i = 0; i < d.ncache; i++)
        if (strcmp(d.cache[i].path, path) == 0)
            return &d.cache[i];
    return NULL;
}

static void cache_drop(void)
{
    for (int i = 0; i < d.ncache; i++)
        ide_defs_free(&d.cache[i].defs);
    d.ncache = 0;
}

// A new entry for path (the oldest dropped when full); its defs are empty.
static entry *cache_add(const char *path)
{
    if (d.ncache == CACHE_MAX) {
        ide_defs_free(&d.cache[0].defs);
        memmove(&d.cache[0], &d.cache[1], (CACHE_MAX - 1) * sizeof d.cache[0]);
        d.ncache--;
    }
    entry *e = &d.cache[d.ncache++];
    snprintf(e->path, sizeof e->path, "%s", path);
    ide_defs_init(&e->defs);
    e->ok = false;
    return e;
}

void ide_def_invalidate(void)
{
    cache_drop();
    if (d.pid >= 0)
        d.stale = true;
}

// ---- Opening the definition -------------------------------------------------------------------

static bool is_code(const ide_file *f)
{
    return f != NULL && f->view == IDE_VIEW_EDITOR && (f->kind == IDE_KIND_LUA || f->kind == IDE_KIND_TEAL);
}

bool ide_def_can_goto(void)
{
    return is_code(ide_tab_current());
}

// Open the file the helper named (relative to the project root, or absolute) at a 0-based place.
static void open_at(const char *name, int line, int col)
{
    char path[IDE_PATH_MAX * 2];
    while (name[0] == '.' && name[1] == '/')
        name += 2;
    if (name[0] == '/')
        snprintf(path, sizeof path, "%s", name);
    else
        snprintf(path, sizeof path, "%s/%s", app.root, name);
    ide_tab_open_quiet(path);
    ide_file *f = ide_tab_editor();
    if (f == NULL || strcmp(f->path, path) != 0)
        return;   // the open failed (a box said why) or it is not text
    ui_code_set_cursor(f->page, (ui_code_pos){ line, col });
    ui_widget_focus(f->page);
    ide_refresh();
}

// ---- The fallback: a text scan ----------------------------------------------------------------

typedef struct {
    char **v;
    int n;
} namelist;

static bool wanted_name(const char *name)
{
    size_t n = strlen(name);
    return (n > 4 && !strcmp(name + n - 4, ".lua")) || (n > 3 && !strcmp(name + n - 3, ".tl"));
}

static void collect(const char *dir, int depth, namelist *l)
{
    DIR *dp = opendir(dir);
    if (dp == NULL)
        return;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL && l->n < SCAN_FILES_MAX) {
        if (de->d_name[0] == '.')
            continue;
        char path[IDE_PATH_MAX * 2];
        struct stat st;
        if (snprintf(path, sizeof path, "%s/%s", dir, de->d_name) >= (int)sizeof path || stat(path, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < SCAN_DEPTH_MAX)
                collect(path, depth + 1, l);
        } else if (S_ISREG(st.st_mode) && wanted_name(de->d_name)) {
            char *copy = strdup(path);
            if (copy != NULL)
                l->v[l->n++] = copy;
        }
    }
    closedir(dp);
}

static int by_path(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static char *read_small(const char *path, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
        return NULL;
    char *buf = malloc(SCAN_FILE_MAX + 1);
    size_t n = buf != NULL ? fread(buf, 1, SCAN_FILE_MAX, fp) : 0;
    fclose(fp);
    if (buf == NULL)
        return NULL;
    buf[n] = '\0';
    *len = n;
    return buf;
}

// Other files of the project, sorted by path: the first definition of word. true when opened.
static bool scan_project(const char *skip, const char *word)
{
    namelist l = { malloc(SCAN_FILES_MAX * sizeof(char *)), 0 };
    if (l.v == NULL)
        return false;
    collect(app.root, 0, &l);
    qsort(l.v, (size_t)l.n, sizeof l.v[0], by_path);
    bool found = false;
    for (int i = 0; i < l.n && !found; i++) {
        size_t len;
        char *text;
        if (strcmp(l.v[i], skip) == 0 || (text = read_small(l.v[i], &len)) == NULL)
            continue;
        int line, col;
        if (ide_defscan_find(text, len, word, -1, &line, &col)) {
            open_at(l.v[i], line, col);
            found = true;
        }
        free(text);
    }
    for (int i = 0; i < l.n; i++)
        free(l.v[i]);
    free(l.v);
    return found;
}

static void fallback(ide_file *f, ui_code_pos pos)
{
    size_t len;
    const char *line = ui_code_line(f->page, pos.line, &len);
    char word[64];
    if (line == NULL || ide_defscan_word(line, len, (size_t)pos.col, word, sizeof word) == 0) {
        note(true, "No name at the cursor");
        return;
    }
    size_t tlen;
    char *text = ui_code_text(f->page, &tlen);   // with the unsaved edits
    int l, c;
    if (text != NULL && ide_defscan_find(text, tlen, word, pos.line, &l, &c)) {
        free(text);
        ui_code_set_cursor(f->page, (ui_code_pos){ l, c });
        ui_widget_focus(f->page);
        ide_refresh();
        return;
    }
    if (scan_project(f->path, word)) {
        free(text);
        return;
    }
    if (text != NULL && ide_defscan_find(text, tlen, word, -1, &l, &c)) {   // below the position
        ui_code_set_cursor(f->page, (ui_code_pos){ l, c });
        ui_widget_focus(f->page);
        ide_refresh();
    } else {
        note(true, "No definition found for %s", word);
    }
    free(text);
}

// ---- The helper -------------------------------------------------------------------------------

// The request's answer, from entry e (cached).
static void answer(ide_file *f, ui_code_pos pos, const entry *e)
{
    const ide_def_ref *r = e->ok ? ide_defs_find(&e->defs, pos.line, pos.col) : NULL;
    if (r != NULL)
        open_at(r->path, r->dline, r->dcol);
    else
        fallback(f, pos);
}

static void start(const char *file);

// The helper for file ended (ok: exit 0 with its output in d.out): keep the answer, then finish
// the request if it is still the one the user wants.
static void complete(const char *file, bool ok, const char *out, size_t n)
{
    char name[IDE_PATH_MAX];
    snprintf(name, sizeof name, "%s", file);
    if (d.stale) {
        d.stale = false;   // a save changed things meanwhile: not kept, asked again below
    } else {
        entry *e = cache_find(name);
        if (e != NULL) {
            ide_defs_free(&e->defs);
            ide_defs_init(&e->defs);
        } else {
            e = cache_add(name);
        }
        if (ok && ide_defs_parse(&e->defs, out, n) >= 0)
            e->ok = true;
        else
            fprintf(stderr, "ide: %s failed on %s: using the text scan\n", HELPER, name);
    }
    if (!d.want)
        return;
    entry *e = cache_find(d.want_file);
    if (e == NULL) {
        start(d.want_file);
        return;
    }
    d.want = false;
    note(false, NULL);
    ide_file *f = ide_tab_editor();
    ui_code_pos cur = { -1, -1 };
    if (f != NULL)
        ui_code_cursor(f->page, &cur);
    // Only when the user is still there: the same file and the click's position.
    if (f != NULL && strcmp(f->path, d.want_file) == 0 && cur.line == d.want_pos.line && cur.col == d.want_pos.col)
        answer(f, d.want_pos, e);
}

static void helper_free(void)
{
    if (d.timer >= 0)
        ui_timer_cancel(d.timer);
    if (d.watch >= 0)
        ui_unwatch_fd(d.watch);
    if (d.fd >= 0)
        close(d.fd);
    d.timer = d.watch = d.fd = -1;
}

static void helper_ended(void)
{
    char file[IDE_PATH_MAX];
    snprintf(file, sizeof file, "%s", d.file);
    int status = 0;
    pid_t pid = d.pid;
    helper_free();
    d.pid = -1;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    char *out = d.out;   // complete() may start the next helper: it gets a clean buffer
    size_t n = d.n;
    d.out = NULL;
    d.n = d.cap = 0;
    bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0 && n <= OUT_MAX;
    complete(file, ok, out != NULL ? out : "", ok ? n : 0);
    free(out);
}

static void on_readable(int fd, short revents, void *user)
{
    (void)revents; (void)user;
    for (;;) {
        char buf[1024];
        ssize_t r = read(fd, buf, sizeof buf);
        if (r > 0) {
            if (d.n + (size_t)r > OUT_MAX) {
                d.n = OUT_MAX + 1;   // too much: a failure, but keep reading so the helper ends
                continue;
            }
            if (d.n + (size_t)r + 1 > d.cap) {
                size_t cap = d.cap == 0 ? 4096 : d.cap * 2;
                while (cap < d.n + (size_t)r + 1)
                    cap *= 2;
                char *p = realloc(d.out, cap);
                if (p == NULL) {
                    d.n = OUT_MAX + 1;
                    continue;
                }
                d.out = p;
                d.cap = cap;
            }
            memcpy(d.out + d.n, buf, (size_t)r);
            d.n += (size_t)r;
            d.out[d.n] = '\0';
        } else if (r < 0 && errno == EINTR) {
            continue;
        } else if (r < 0 && errno == EAGAIN) {
            return;
        } else {
            helper_ended();   // end of file (or a read error)
            return;
        }
    }
}

static void on_timeout(int id, void *user)
{
    (void)id; (void)user;
    d.timer = -1;
    fprintf(stderr, "ide: %s took more than %d s on %s: killed\n", HELPER, HELPER_TIMEOUT_MS / 1000, d.file);
    if (d.pid >= 0)
        kill(d.pid, SIGKILL);   // the pipe closes: on_readable ends it
}

// Run the helper on file. A failure to start is an answer too (the scan takes over).
static void start(const char *file)
{
    int fd[2];
    if (pipe(fd) != 0) {
        fprintf(stderr, "ide: pipe: %s\n", strerror(errno));
        snprintf(d.file, sizeof d.file, "%s", file);
        d.n = 0;
        complete(file, false, "", 0);
        return;
    }
    fcntl(fd[0], F_SETFL, fcntl(fd[0], F_GETFL) | O_NONBLOCK);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    int nul = open("/dev/null", O_RDWR);   // stdin and stderr (the failure reason is not shown)
    if (nul >= 0) {
        posix_spawn_file_actions_adddup2(&fa, nul, 0);
        posix_spawn_file_actions_adddup2(&fa, nul, 2);
        posix_spawn_file_actions_addclose(&fa, nul);
    }
    size_t rl = strlen(app.root);
    const char *rel = strncmp(file, app.root, rl) == 0 && file[rl] == '/' ? file + rl + 1 : file;
    char interp[IDE_PATH_MAX], arg[IDE_PATH_MAX];
    snprintf(interp, sizeof interp, "%s", app.conf.lua);
    snprintf(arg, sizeof arg, "%s", rel);
    char *argv[] = { interp, HELPER, arg, NULL };
    pid_t pid = ide_spawn(argv, &fa, false);
    int err = errno;
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (nul >= 0)
        close(nul);
    snprintf(d.file, sizeof d.file, "%s", file);
    d.n = 0;
    if (pid < 0) {
        close(fd[0]);
        fprintf(stderr, "ide: can't run %s %s: %s\n", interp, HELPER, strerror(err));
        complete(file, false, "", 0);
        return;
    }
    d.pid = pid;
    d.fd = fd[0];
    d.watch = ui_watch_fd(fd[0], POLLIN, on_readable, NULL);
    d.timer = ui_timer(HELPER_TIMEOUT_MS, false, on_timeout, NULL);
    if (d.watch < 0)
        on_timeout(0, NULL);   // can't watch it: kill it and take the scan
}

// ---- The requests -----------------------------------------------------------------------------

void ide_def_goto(ide_file *f, ui_code_pos pos)
{
    if (!is_code(f))
        return;
    note(false, NULL);
    d.want = false;
    // The helper reads the file from disk: with unsaved edits its positions would not match.
    if (ui_code_modified(f->page)) {
        fallback(f, pos);
        return;
    }
    entry *e = cache_find(f->path);
    if (e != NULL) {
        answer(f, pos, e);
        return;
    }
    d.want = true;
    snprintf(d.want_file, sizeof d.want_file, "%s", f->path);
    d.want_pos = pos;
    note(false, "Indexing...");
    if (d.pid < 0)
        start(f->path);   // may finish at once (a start failure)
}

void ide_def_goto_cursor(void)
{
    ide_file *f = ide_tab_editor();
    ui_code_pos p;
    if (f != NULL && ui_code_cursor(f->page, &p) == 0)
        ide_def_goto(f, p);
}

void ide_def_reset(void)
{
    d.want = false;
    if (d.pid >= 0) {
        pid_t pid = d.pid;
        kill(pid, SIGKILL);
        helper_free();
        d.pid = -1;
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR)
            ;
    }
    d.stale = false;
    free(d.out);
    d.out = NULL;
    d.n = d.cap = 0;
    cache_drop();
    note(false, NULL);
}
