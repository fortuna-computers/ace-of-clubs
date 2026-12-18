// ide_run.c -- Run > Play, Check, Build to Lua, Stop and the output pane (task 9.5e4, 5.4e).
// Play runs the project's main.lua with Lua; for main.tl it first builds the changed .tl files
// to .compiled/ (tl_build.lua, 5.4k) and runs .compiled/main.lua, on a pty; the output
// goes to a terminal widget under the tabs and through the error scanner, so F4 can open the
// file and line of a Lua or Teal error (a .compiled/X.lua or RAM build location opens X.tl). Check runs
// `tl check` on the project's .tl files, Build to Lua tl_build.lua --all, the same way. One run at a time. A run is an ide_seq: Play, Check and
// Build are one command, a Git item (ide_git.c, 14.24e) up to three, each on a pty of its
// own, the next started when the one before exited 0.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <termios.h>
#include <unistd.h>

#include <ace/config.h>

#include "ide.h"
#include "ide_errscan.h"
#include "ide_seq.h"
#include "ide_util.h"
#include "ui_term.h"

#define STOP_POLL_MS 100
#define STOP_GRACE_MS 2000   // after the hang-up, then SIGHUP; the same again, then SIGKILL
#define READ_MAX 512

extern char **environ;

static struct {
    int master;               // -1: nothing runs
    pid_t child;
    int watch;                // ui_watch_fd id
    int timer;                // the stop poll's timer id, -1 none
    int waited_ms;
    bool stopping;            // Stop was asked: the end prints [stopped]
    void (*then)(void);       // called when this run ends (Play again, a Git item), or NULL
    void (*on_end)(int code); // the run's own end hook (Git), or NULL; code -1: stopped or failed
    ide_seq seq;              // the run's commands
    bool shown;               // the output pane is visible
    ide_errscan *scan;
    char err[IDE_PATH_MAX + 24];   // "Error: file:line", "" none
    char err_path[IDE_PATH_MAX];
    int err_line, err_col;    // err_col -1: the location has none
} run = { .master = -1, .watch = -1, .timer = -1 };

bool ide_run_running(void)
{
    return run.master >= 0 || run.child > 0;
}

const char *ide_run_error(void)
{
    return run.err[0] != '\0' ? run.err : NULL;
}

static void on_input(ui_widget *w, int event, void *arg, void *user);
static void on_resized(ui_widget *w, int event, void *arg, void *user);
static void on_click(ui_widget *w, int event, void *arg, void *user);

// ---- The pane ----------------------------------------------------------------------------

// The pane's header row: "Output" and a close button at its right (Ctrl+J and View > Output
// also hide it; the button is the one a mouse finds).
#define HEAD_H 18
static ui_widget *head_label, *head_close;

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ide_run_toggle_output();
}

void ide_run_init(void)
{
    ui_widget *pane = ui_split_pane(app.rsplit, 1);
    head_label = ui_label_new(pane, 4, 1, 80, HEAD_H - 2, "Output");
    head_close = ui_button_new(pane, 0, 1, HEAD_H - 2, HEAD_H - 2, "x");
    if (head_close != NULL)
        ui_on(head_close, UI_CLICKED, on_close, NULL);
    app.out = ui_term_new(pane, 0, HEAD_H, 24, 80);
    run.scan = ide_errscan_new();
    if (app.out == NULL || run.scan == NULL) {
        fprintf(stderr, "ide: can't make the output pane: %s\n", strerror(errno));
        return;
    }
    ui_on(app.out, UI_TERM_INPUT, on_input, NULL);
    ui_on(app.out, UI_TERM_RESIZED, on_resized, NULL);
    ui_on(app.out, UI_TERM_CLICK, on_click, NULL);
    ui_split_show(app.rsplit, 1, false);
}

void ide_run_layout(int w, int h)
{
    if (app.out == NULL || !run.shown)
        return;
    if (head_label != NULL)
        ui_widget_move(head_label, 4, 1, w - HEAD_H - 8 > 1 ? w - HEAD_H - 8 : 1, HEAD_H - 2);
    if (head_close != NULL)
        ui_widget_move(head_close, w - HEAD_H, 1, HEAD_H - 2, HEAD_H - 2);
    // rows and columns follow; on_resized tells the pty
    ui_widget_move(app.out, 0, HEAD_H, w, h - HEAD_H > 1 ? h - HEAD_H : 1);
}

// The widget's rows or columns changed: tell the program (as term.c).
static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    if (run.master < 0)
        return;
    struct winsize ws = { 0 };
    int rows, cols;
    ui_term_size(w, &rows, &cols);
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;
    if (ioctl(run.master, TIOCSWINSZ, &ws) < 0)
        fprintf(stderr, "ide: TIOCSWINSZ %dx%d: %s\n", rows, cols, strerror(errno));
}

static void show_output(bool on)
{
    if (app.out == NULL || run.shown == on)
        return;
    run.shown = on;
    ui_split_show(app.rsplit, 1, on);
    if (on)
        ui_split_set_size(app.rsplit, app.conf.output_height);
}

void ide_run_toggle_output(void)
{
    show_output(!run.shown);
}

void ide_run_output_changed(void)
{
    ide_conf next = app.conf;
    next.output_height = ui_split_size(app.rsplit);
    ide_conf_commit(&next);
}

static void out_text(const char *s)
{
    ui_term_write(app.out, s, strlen(s));
}

// ---- The end -------------------------------------------------------------------------------

static bool start_current(void);

static void finish(int status, bool reaped)
{
    if (run.watch >= 0)
        ui_unwatch_fd(run.watch);
    if (run.timer >= 0)
        ui_timer_cancel(run.timer);
    if (run.master >= 0)
        close(run.master);
    run.watch = run.timer = -1;
    run.master = -1;
    run.child = 0;
    char line[IDE_PATH_MAX + 48];
    int code = 0;
    if (!reaped)
        code = 1;
    else
        code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    char result[IDE_PATH_MAX];
    if (run.stopping) {
        snprintf(line, sizeof line, "\r\n\x1b[90m[stopped]\x1b[0m\r\n");
    } else if (ide_seq_exited(&run.seq, code, result, sizeof result)) {
        if (start_current())   // the next command; a failure to start ends the run below
            return;
        code = -1;
        line[0] = '\0';
    } else {
        snprintf(line, sizeof line, "\r\n\x1b[90m%s\x1b[0m\r\n", result);
    }
    out_text(line);
    const char *path;
    int ln, col;
    if (!run.stopping && run.seq.kind != IDE_SEQ_GIT && code != 0
        && ide_errscan_result(run.scan, &path, &ln, &col) == 1) {
        snprintf(run.err_path, sizeof run.err_path, "%s", path);
        run.err_line = ln;
        run.err_col = col;
        snprintf(run.err, sizeof run.err, "Error: %s:%d (F4 or Ctrl+click)", path, ln);
    }
    void (*again)(void) = run.then;
    void (*end)(int) = run.on_end;
    int end_code = run.stopping ? -1 : code;
    run.stopping = false;
    run.then = NULL;
    run.on_end = NULL;
    ide_seq_free(&run.seq);
    if (end != NULL)
        end(end_code);
    ide_refresh();
    if (again)
        again();
}

static void reap_poll(int id, void *user)
{
    (void)user;
    if (run.child == 0) {
        // An orphan timer (no run): it must not finish or kill anything (16.44).
        ui_timer_cancel(id);
        if (run.timer == id)
            run.timer = -1;
        fprintf(stderr, "ide: reap timer with no run: stopped\n");
        return;
    }
    int status;
    pid_t r = waitpid(run.child, &status, WNOHANG);
    if (r == run.child) {
        finish(status, true);   // cancels this repeating timer: safe from inside its callback
        return;
    }
    if (r < 0 && errno != EINTR) {
        fprintf(stderr, "ide: waitpid %d: %s\n", (int)run.child, strerror(errno));
        finish(0, false);
        return;
    }
    run.waited_ms += STOP_POLL_MS;
    if (run.waited_ms == STOP_GRACE_MS) {
        fprintf(stderr, "ide: pid %d did not end after the hang-up: SIGHUP\n", (int)run.child);
        kill(run.child, SIGHUP);
    } else if (run.waited_ms == 2 * STOP_GRACE_MS) {
        fprintf(stderr, "ide: pid %d ignored SIGHUP: SIGKILL\n", (int)run.child);
        kill(run.child, SIGKILL);
    }
}

// Close the master (the hang-up) and wait for the child on a timer, so the loop never blocks.
static void begin_hangup(void)
{
    if (run.watch >= 0)
        ui_unwatch_fd(run.watch);
    run.watch = -1;
    if (run.master >= 0)
        close(run.master);
    run.master = -1;
    run.waited_ms = 0;
    run.timer = ui_timer(STOP_POLL_MS, true, reap_poll, NULL);
    if (run.timer < 0)
        fprintf(stderr, "ide: can't start the stop timer: %s\n", strerror(errno));
}

void ide_run_stop(void)
{
    if (!ide_run_running() || run.stopping)
        return;
    run.stopping = true;
    begin_hangup();
    ide_refresh();
}

void ide_run_stop_now(void)
{
    if (!ide_run_running())
        return;
    run.stopping = true;
    run.then = NULL;
    if (run.watch >= 0)
        ui_unwatch_fd(run.watch);
    if (run.timer >= 0)
        ui_timer_cancel(run.timer);
    run.watch = run.timer = -1;
    if (run.master >= 0)
        close(run.master);
    run.master = -1;
    int status = 0;
    bool reaped = false;
    for (int waited = 0; waited <= 2 * STOP_GRACE_MS + 500 && !reaped; waited += 50) {
        if (waited == STOP_GRACE_MS)
            kill(run.child, SIGHUP);
        else if (waited == 2 * STOP_GRACE_MS)
            kill(run.child, SIGKILL);
        if (waitpid(run.child, &status, WNOHANG) == run.child)
            reaped = true;
        else
            nanosleep(&(struct timespec){ .tv_nsec = 50 * 1000000L }, NULL);
    }
    finish(status, reaped);
}

static void on_master(int fd, short revents, void *user)
{
    (void)revents; (void)user;
    char buf[READ_MAX];
    ssize_t n = read(fd, buf, sizeof buf);
    if (n > 0) {
        ui_term_write(app.out, buf, (size_t)n);
        if (run.seq.kind != IDE_SEQ_GIT)
            ide_errscan_feed(run.scan, buf, (size_t)n);
        return;
    }
    if (n < 0 && (errno == EAGAIN || errno == EINTR))
        return;
    if (n < 0 && errno != EIO)
        fprintf(stderr, "ide: read: %s\n", strerror(errno));
    // End of file or EIO: every slave fd is closed. The program is normally gone, but one that
    // closed its stdio and runs on is not: poll for it like a Stop does, never block.
    int status = 0;
    pid_t r = waitpid(run.child, &status, WNOHANG);
    if (r == run.child) {
        finish(status, true);
        return;
    }
    if (r < 0 && errno != EINTR) {
        fprintf(stderr, "ide: waitpid %d: %s\n", (int)run.child, strerror(errno));
        finish(0, false);
        return;
    }
    begin_hangup();
}

static void on_input(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_term_data *d = arg;
    size_t done = 0;
    while (run.master >= 0 && done < d->len) {
        ssize_t n = write(run.master, d->bytes + done, d->len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno != EIO)   // EIO: the program is gone, on_master will see it
                fprintf(stderr, "ide: write: %s\n", strerror(errno));
            return;
        }
        done += (size_t)n;
    }
}

// ---- Play ----------------------------------------------------------------------------------

// The project's main file: main.tl, else main.lua. NULL: neither is there (a box says so;
// nothing else is guessed).
static bool has_file(const char *name)
{
    char full[IDE_PATH_MAX * 2];
    struct stat st;
    snprintf(full, sizeof full, "%s/%s", app.root, name);
    return stat(full, &st) == 0 && S_ISREG(st.st_mode);
}

static const char *find_main(void)
{
    const char *name = ide_main_pick(has_file(IDE_MAIN_TL), has_file(IDE_MAIN));
    if (name != NULL)
        return name;
    char t[IDE_PATH_MAX + 80];
    snprintf(t, sizeof t, "Can't run: %s has no %s or %s", app.name, IDE_MAIN, IDE_MAIN_TL);
    ui_message_box_run(app.win, "IDE", t, UI_MB_OK | UI_MB_ERROR);
    return NULL;
}

pid_t ide_spawn(char *const argv[], const posix_spawn_file_actions_t *fa, bool own_group)
{
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    if (own_group) {
        posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
        posix_spawnattr_setpgroup(&at, 0);   // its own group: the pty's foreground job
    }
    // posix_spawn has no chdir here: the child inherits ours, so move there around the spawn.
    char old[IDE_PATH_MAX * 2];
    bool moved = getcwd(old, sizeof old) != NULL && chdir(app.root) == 0;
    if (!moved)
        fprintf(stderr, "ide: can't change to %s: %s (running from the current folder)\n",
                app.root, strerror(errno));
    pid_t pid;
    int err = posix_spawn(&pid, argv[0], fa, &at, argv, environ);
    if (moved && chdir(old) != 0)
        fprintf(stderr, "ide: can't change back to %s: %s\n", old, strerror(errno));
    posix_spawnattr_destroy(&at);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return pid;
}

static pid_t spawn_on_pty(int slave, char *const argv[], bool teal)
{
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_adddup2(&fa, slave, fd);
    // A Teal run finds the project's modules in the play folder (.compiled/ or the RAM build) first (the default path after, ";;").
    // posix_spawn here only passes the caller's environ (DECISIONS "Program-facing spawn"), so
    // set LUA_PATH in ours around the spawn and put the old value back.
    char *old_path = NULL;
    bool had_path = false;
    if (teal) {
        const char *cur = getenv("LUA_PATH");
        had_path = cur != NULL;
        old_path = had_path ? strdup(cur) : NULL;
        int err = had_path && old_path == NULL ? ENOMEM : 0;
        char lp[IDE_PATH_MAX * 2 + 32];
        const char *d = app.play_dir[0] != '\0' ? app.play_dir : IDE_COMPILED;
        const char *dot = d[0] == '/' ? "" : "./";   // IDE_COMPILED is relative to the project
        snprintf(lp, sizeof lp, "%s%s/?.lua;%s%s/?/init.lua;;", dot, d, dot, d);
        if (err == 0 && setenv("LUA_PATH", lp, 1) != 0)
            err = errno;
        if (err != 0) {
            free(old_path);
            posix_spawn_file_actions_destroy(&fa);
            errno = err;
            return -1;
        }
    }
    pid_t pid = ide_spawn(argv, &fa, true);
    int err = errno;
    if (teal) {
        if (had_path ? setenv("LUA_PATH", old_path, 1) != 0 : unsetenv("LUA_PATH") != 0)
            fprintf(stderr, "ide: can't restore LUA_PATH: %s\n", strerror(errno));
        free(old_path);
    }
    posix_spawn_file_actions_destroy(&fa);
    errno = err;
    return pid;
}

// The run's header line for its current command: Play's main file (its last argument), or
// "git add -A", "tl check a.tl b.tl" (cut when long).
static void out_header(char *const *argv)
{
    char head[IDE_PATH_MAX + 24] = "";
    const char *step = "";
    ide_seq_current(&run.seq, &step);
    if (run.seq.teal && strcmp(step, "play") == 0)
        return;   // the build step's header (main.tl) already says what runs
    if (run.seq.teal) {
        snprintf(head, sizeof head, "%s", IDE_MAIN_TL);
    } else if (run.seq.kind == IDE_SEQ_PLAY) {
        int last = 1;
        while (argv[last + 1] != NULL)
            last++;
        snprintf(head, sizeof head, "%s", argv[last]);
    } else {
        const char *name = strrchr(argv[0], '/');
        snprintf(head, sizeof head, "%s", name != NULL ? name + 1 : argv[0]);
        for (int i = 1; argv[i] != NULL; i++) {
            size_t len = strlen(head);
            snprintf(head + len, sizeof head - len, " %s", argv[i]);
        }
    }
    out_text("\x1b[90m\xe2\x96\xb6 ");
    out_text(head);
    out_text("\x1b[0m\r\n");
}

// Start the run's current command on a new pty. false: it couldn't (a box said why).
static bool start_current(void)
{
    char *const *argv = ide_seq_current(&run.seq, NULL);
    if (argv == NULL)
        return false;
    int rows, cols;
    ui_term_size(app.out, &rows, &cols);
    struct winsize ws = { .ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols };
    int master, slave;
    if (openpty(&master, &slave, NULL, NULL, &ws) < 0) {
        ide_error("open a terminal for", argv[0], errno);
        return false;
    }
    setenv("TERM", "xterm-16color", 1);
    pid_t pid = spawn_on_pty(slave, argv, run.seq.teal);
    int err = errno;
    if (pid > 0 && tcsetpgrp(slave, pid) < 0)
        fprintf(stderr, "ide: tcsetpgrp %d: %s\n", (int)pid, strerror(errno));
    close(slave);
    if (pid < 0) {
        close(master);
        ide_error("run", argv[0], err);
        return false;
    }
    out_header(argv);
    run.master = master;
    run.child = pid;
    run.watch = ui_watch_fd(master, POLLIN, on_master, NULL);
    ide_refresh();
    return true;
}

bool ide_run_free(const char *question, void (*again)(void))
{
    if (!ide_run_running())
        return true;
    if (run.stopping)
        run.then = again;
    else if (ui_message_box_run(app.win, "IDE", question, UI_MB_YES_NO | UI_MB_QUESTION) == UI_ID_YES
             && ide_run_running()) {
        run.then = again;
        ide_run_stop();
    }
    return false;
}

bool ide_run_start(ide_seq *seq, void (*on_end)(int code))
{
    if (app.out == NULL || ide_run_running() || ide_seq_current(seq, NULL) == NULL) {
        ide_seq_free(seq);
        return false;
    }
    show_output(true);
    if (app.conf.clear_output) {
        ui_term_clear_scrollback(app.out);
        out_text("\x1b[2J\x1b[H");
    } else {
        out_text("\r\n");
    }
    ide_errscan_reset(run.scan);
    run.err[0] = run.err_path[0] = '\0';
    run.err_line = 0;
    run.err_col = -1;
    run.stopping = false;
    run.seq = *seq;   // the strings move to the run
    ide_seq_init(seq, seq->kind);
    if (!start_current()) {
        ide_seq_free(&run.seq);
        if (on_end != NULL)
            on_end(-1);
        ide_refresh();
        return false;
    }
    run.on_end = on_end;
    ui_widget_focus(app.out);
    return true;
}

static void on_build_end(int code);

void ide_run_play(void)
{
    if (!app.open || app.out == NULL)
        return;
    if (!ide_run_free("The program is still running. Restart it?", ide_run_play))
        return;
    const char *main_name = find_main();
    if (main_name == NULL)
        return;
    if (app.conf.save_before_run && !ide_tab_save_all())
        return;

    char lua[ACE_CONFIG_VALUE_MAX + 1], main_file[IDE_PATH_MAX], build[] = IDE_TL_BUILD;
    char play_dir[IDE_PATH_MAX], compiled[IDE_PATH_MAX + 16], out_opt[] = "--out";
    struct stat tmp_st;
    bool has_ram = stat("/tmp", &tmp_st) == 0 && S_ISDIR(tmp_st.st_mode);
    ide_play_dir(app.root, has_ram, play_dir, sizeof play_dir);
    snprintf(compiled, sizeof compiled, "%s/main.lua", play_dir);
    snprintf(lua, sizeof lua, "%s", app.conf.lua);
    snprintf(main_file, sizeof main_file, "%s", main_name);
    bool teal = strcmp(main_name, IDE_MAIN_TL) == 0;
    char *lua_argv[] = { lua, main_file, NULL };
    char *build_argv[] = { lua, build, out_opt, play_dir, NULL };
    char *teal_argv[] = { lua, compiled, NULL };

    ide_seq seq;
    ide_seq_init(&seq, IDE_SEQ_PLAY);
    seq.teal = teal;
    if (teal)
        snprintf(app.play_dir, sizeof app.play_dir, "%s", play_dir);
    if ((teal && ide_seq_push(&seq, "build", build_argv) != 0)
        || ide_seq_push(&seq, "play", teal ? teal_argv : lua_argv) != 0) {
        ide_error("run", lua, errno);
        ide_seq_free(&seq);
        return;
    }
    ide_run_start(&seq, teal ? on_build_end : NULL);
}

// ---- Check and Build to Lua ----------------------------------------------------------------

// ide_tl_files' reader: one folder of the project, from the disk.
static int read_dir(const char *rel, ide_entry **out, size_t *count, void *user)
{
    (void)user;
    char dir[IDE_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s%s%s", app.root, rel[0] != '\0' ? "/" : "", rel);
    DIR *d = opendir(dir);
    if (d == NULL) {
        fprintf(stderr, "ide: can't read %s: %s\n", dir, strerror(errno));
        return -1;
    }
    ide_entry *e = NULL;
    size_t n = 0, cap = 0;
    struct dirent *de;
    int err = 0;
    while (err == 0 && (de = readdir(d)) != NULL) {
        if (!ide_tree_shown(de->d_name))
            continue;
        char path[IDE_PATH_MAX * 3];
        struct stat st;
        if ((size_t)snprintf(path, sizeof path, "%s/%s", dir, de->d_name) >= sizeof path
            || stat(path, &st) != 0)
            continue;   // too long for a project path, or gone meanwhile
        if (n == cap) {
            size_t c = cap > 0 ? cap * 2 : 16;
            ide_entry *ne = realloc(e, c * sizeof *ne);
            if (ne == NULL) {
                err = ENOMEM;
                break;
            }
            e = ne;
            cap = c;
        }
        if ((e[n].name = strdup(de->d_name)) == NULL) {
            err = ENOMEM;
            break;
        }
        e[n++].dir = S_ISDIR(st.st_mode);
    }
    closedir(d);
    if (err != 0) {
        for (size_t i = 0; i < n; i++)
            free(e[i].name);
        free(e);
        errno = err;
        return -1;
    }
    *out = e;
    *count = n;
    return 0;
}

static void on_build_end(int code)
{
    (void)code;   // a failed build may still have written some files
    ide_tree_refresh();
}

// Check: tl check on the project's .tl files (.d.tl too), in the output pane.
static void run_tl(ide_seq_kind kind, const char *verb, bool decls, void (*again)(void))
{
    if (!app.open || app.out == NULL || !ide_run_free("Stop the program?", again))
        return;
    if (app.conf.save_before_run && !ide_tab_save_all())
        return;
    char **files = NULL;
    int n = ide_tl_files(read_dir, NULL, decls, &files);
    if (n < 0) {
        ide_error("read the Teal files of", app.root, errno);
        return;
    }
    if (n == 0 || n > IDE_TL_FILES_MAX) {
        char t[80];
        if (n == 0)
            snprintf(t, sizeof t, "No Teal files in this project.");
        else
            snprintf(t, sizeof t, "Too many .tl files (%d, at most %d).", n, IDE_TL_FILES_MAX);
        ui_message_box_run(app.win, "IDE", t, UI_MB_OK | (n == 0 ? UI_MB_INFO : UI_MB_ERROR));
        ide_tl_files_free(files, n);
        return;
    }
    char *argv[IDE_SEQ_ARGS + 1];
    char tl[] = IDE_TL, v[16];
    snprintf(v, sizeof v, "%s", verb);
    argv[0] = tl;
    argv[1] = v;
    for (int i = 0; i < n; i++)
        argv[2 + i] = files[i];
    argv[2 + n] = NULL;
    ide_seq seq;
    ide_seq_init(&seq, kind);
    int rc = ide_seq_push(&seq, verb, argv);
    int err = errno;
    ide_tl_files_free(files, n);
    if (rc != 0) {
        ide_error("run", IDE_TL, err);
        return;
    }
    ide_run_start(&seq, NULL);
}

void ide_run_check(void)
{
    run_tl(IDE_SEQ_CHECK, "check", true, ide_run_check);
}

// Build to Lua: tl_build.lua --all, every .tl file to .compiled/.
void ide_run_build(void)
{
    if (!app.open || app.out == NULL || !ide_run_free("Stop the program?", ide_run_build))
        return;
    if (app.conf.save_before_run && !ide_tab_save_all())
        return;
    char lua[ACE_CONFIG_VALUE_MAX + 1], build[] = IDE_TL_BUILD, all[] = "--all";
    snprintf(lua, sizeof lua, "%s", app.conf.lua);
    char *argv[] = { lua, build, all, NULL };
    ide_seq seq;
    ide_seq_init(&seq, IDE_SEQ_BUILD);
    if (ide_seq_push(&seq, "build", argv) != 0) {
        ide_error("run", lua, errno);
        return;
    }
    ide_run_start(&seq, on_build_end);
}

// ---- Go to Error ---------------------------------------------------------------------------

// Open path (relative ones against the project root) with the cursor at line, col (1-based;
// tl's column counts bytes, Lua's errors have none: col <= 0).
static void open_location(const char *loc, int line, int col)
{
    char path[IDE_PATH_MAX * 2];
    const char *p = loc;
    while (p[0] == '.' && p[1] == '/')
        p += 2;
    if (p[0] == '/')
        snprintf(path, sizeof path, "%s", p);
    else
        snprintf(path, sizeof path, "%s/%s", app.root, p);
    char src[IDE_PATH_MAX * 2];
    if (ide_compiled_source(p, app.play_dir[0] != '\0' ? app.play_dir : NULL, src, sizeof src)) {
        char tl_path[IDE_PATH_MAX * 2];
        snprintf(tl_path, sizeof tl_path, "%s/%s", app.root, src);
        if (access(tl_path, F_OK) == 0) {   // the Teal source of a built file, same line
            snprintf(path, sizeof path, "%s", tl_path);
            col = -1;
        }
    }
    ide_tab_open_quiet(path);
    ide_file *f = ide_tab_editor();
    if (f == NULL || strcmp(f->path, path) != 0)
        return;   // the open failed (a box said why) or it is not text
    ui_code_set_cursor(f->page, (ui_code_pos){ line - 1, col > 0 ? col - 1 : 0 });
    ui_widget_focus(f->page);
    ide_refresh();
}

void ide_run_goto_error(void)
{
    if (run.err_line > 0)
        open_location(run.err_path, run.err_line, run.err_col);
}

// Ctrl+click in the output: the location under the click, if any.
static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_term_click *ck = arg;
    char path[IDE_PATH_MAX];
    int line, col;
    if (ide_errscan_line(ck->line, ck->len, ck->col, path, sizeof path, &line, &col))
        open_location(path, line, col);
}
