// ide_run.c -- Run > Play, Stop and the output pane (task 9.5e4). Play runs the project's main
// file with Lua on a pty; the output goes to a terminal widget under the tabs and through the
// error scanner, so F4 can open the file and line of a Lua error. One run at a time.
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
#include <termios.h>
#include <unistd.h>

#include <ace/config.h>

#include "ide.h"
#include "ide_errscan.h"
#include "ide_util.h"
#include "ui_term.h"

#define LUA_DEFAULT "/sys/sh/lua"
#define STOP_POLL_MS 100
#define STOP_GRACE_MS 2000   // after the hang-up, then SIGHUP
#define READ_MAX 512
#define ARGS_MAX 32

extern char **environ;

static struct {
    int master;               // -1: nothing runs
    pid_t child;
    int watch;                // ui_watch_fd id
    int timer;                // the stop poll's timer id, -1 none
    int waited_ms;
    bool stopping;            // Stop was asked: the end prints [stopped]
    bool restart;             // Play again when this run ends
    bool shown;               // the output pane is visible
    ide_errscan *scan;
    char err[IDE_PATH_MAX + 24];   // "Error: file:line", "" none
    char err_path[IDE_PATH_MAX];
    int err_line;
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

// ---- The pane ----------------------------------------------------------------------------

void ide_run_init(void)
{
    ui_widget *pane = ui_split_pane(app.rsplit, 1);
    app.out = ui_term_new(pane, 0, 0, 24, 80);
    run.scan = ide_errscan_new();
    if (app.out == NULL || run.scan == NULL) {
        fprintf(stderr, "ide: can't make the output pane: %s\n", strerror(errno));
        return;
    }
    ui_on(app.out, UI_TERM_INPUT, on_input, NULL);
    ui_on(app.out, UI_TERM_RESIZED, on_resized, NULL);
    ui_split_show(app.rsplit, 1, false);
}

void ide_run_layout(int w, int h)
{
    if (app.out != NULL && run.shown)
        ui_widget_move(app.out, 0, 0, w, h);   // rows and columns follow; on_resized tells the pty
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
        ui_split_set_size(app.rsplit, ide_config_size("output_height", 120, 48, 1024));
}

void ide_run_toggle_output(void)
{
    show_output(!run.shown);
}

void ide_run_output_changed(void)
{
    char s[16];
    snprintf(s, sizeof s, "%d", ui_split_size(app.rsplit));
    if (ace_config_set("ide", "output_height", s) != 0)
        fprintf(stderr, "ide: can't save [ide] output_height: %s\n", strerror(errno));
}

static void out_text(const char *s)
{
    ui_term_write(app.out, s, strlen(s));
}

// ---- The end -------------------------------------------------------------------------------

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
    if (run.stopping)
        snprintf(line, sizeof line, "\r\n\x1b[90m[stopped]\x1b[0m\r\n");
    else
        snprintf(line, sizeof line, "\r\n\x1b[90m[exited %d]\x1b[0m\r\n", code);
    out_text(line);
    const char *path;
    int ln;
    if (!run.stopping && code != 0 && ide_errscan_result(run.scan, &path, &ln) == 1) {
        snprintf(run.err_path, sizeof run.err_path, "%s", path);
        run.err_line = ln;
        snprintf(run.err, sizeof run.err, "Error: %s:%d", path, ln);
    }
    bool again = run.restart;
    run.stopping = run.restart = false;
    ide_refresh();
    if (again)
        ide_run_play();
}

static void reap_poll(int id, void *user)
{
    (void)id; (void)user;
    int status;
    pid_t r = waitpid(run.child, &status, WNOHANG);
    if (r == run.child) {
        run.timer = -1;   // a repeating timer being cancelled from inside is fine
        finish(status, true);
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
    run.restart = false;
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
    for (int waited = 0; waited <= STOP_GRACE_MS + 500 && !reaped; waited += 50) {
        if (waited == STOP_GRACE_MS)
            kill(run.child, SIGHUP);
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
        ide_errscan_feed(run.scan, buf, (size_t)n);
        return;
    }
    if (n < 0 && (errno == EAGAIN || errno == EINTR))
        return;
    if (n < 0 && errno != EIO)
        fprintf(stderr, "ide: read: %s\n", strerror(errno));
    // End of file or EIO: every slave fd is closed, the program is gone.
    int status = 0;
    bool reaped = waitpid(run.child, &status, 0) == run.child;
    if (!reaped)
        fprintf(stderr, "ide: waitpid %d: %s\n", (int)run.child, strerror(errno));
    finish(status, reaped);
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

static bool config_on(const char *key)
{
    char buf[ACE_CONFIG_VALUE_MAX + 1];
    if (ace_config_get("ide", key, "1", buf, sizeof buf) != 0)
        return true;
    return strcmp(buf, "0") != 0 && strcmp(buf, "no") != 0 && strcmp(buf, "off") != 0;
}

// What to run, relative to the project folder (or absolute): the project's main file when it
// exists, else the current tab's file when it is Lua. false: nothing (a box said so).
static bool pick_main(char *out, size_t size)
{
    char full[IDE_PATH_MAX * 2];
    struct stat st;
    snprintf(full, sizeof full, "%s/%s", app.root, app.proj.main);
    if (stat(full, &st) == 0 && S_ISREG(st.st_mode)) {
        snprintf(out, size, "%s", app.proj.main);
        return true;
    }
    ide_file *f = ide_tab_current();
    if (f != NULL && f->view == IDE_VIEW_EDITOR && f->kind == IDE_KIND_LUA) {
        char rel[IDE_PATH_MAX];
        if (ide_rel_path(app.root, f->path, rel, sizeof rel) == 0 && rel[0] != '\0')
            snprintf(out, size, "%s", rel);
        else
            snprintf(out, size, "%s", f->path);
        return true;
    }
    char t[IDE_PATH_MAX + 40];
    snprintf(t, sizeof t, "Nothing to run: %s not found", app.proj.main);
    ui_message_box_run(app.win, "IDE", t, UI_MB_OK | UI_MB_INFO);
    return false;
}

static pid_t spawn_lua(int slave, const char *lua, char **argv)
{
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_adddup2(&fa, slave, fd);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);   // its own group: the pty's foreground job
    // posix_spawn has no chdir here: the child inherits ours, so move there around the spawn.
    char old[IDE_PATH_MAX * 2];
    bool moved = getcwd(old, sizeof old) != NULL && chdir(app.root) == 0;
    if (!moved)
        fprintf(stderr, "ide: can't change to %s: %s (running from the current folder)\n",
                app.root, strerror(errno));
    pid_t pid;
    int err = posix_spawn(&pid, lua, &fa, &at, argv, environ);
    if (moved && chdir(old) != 0)
        fprintf(stderr, "ide: can't change back to %s: %s\n", old, strerror(errno));
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (err != 0) {
        errno = err;
        return -1;
    }
    return pid;
}

void ide_run_play(void)
{
    if (!app.open || app.out == NULL)
        return;
    if (ide_run_running()) {
        if (run.stopping)
            run.restart = true;
        else if (ui_message_box_run(app.win, "IDE", "The program is still running. Restart it?",
                                    UI_MB_YES_NO | UI_MB_QUESTION) == UI_ID_YES && ide_run_running()) {
            run.restart = true;
            ide_run_stop();
        }
        return;
    }
    char main_file[IDE_PATH_MAX];
    if (!pick_main(main_file, sizeof main_file))
        return;
    if (config_on("save_before_run") && !ide_tab_save_all())
        return;

    char lua[ACE_CONFIG_VALUE_MAX + 1];
    if (ace_config_get("ide", "lua", LUA_DEFAULT, lua, sizeof lua) != 0 || lua[0] == '\0')
        snprintf(lua, sizeof lua, "%s", LUA_DEFAULT);
    char args[IDE_PATH_MAX];
    snprintf(args, sizeof args, "%s", app.proj.args);
    char *argv[ARGS_MAX + 3];
    int argc = 0;
    argv[argc++] = lua;
    argv[argc++] = main_file;
    size_t n = ide_split_args(args, argv + argc, ARGS_MAX);
    argc += (int)(n < ARGS_MAX ? n : ARGS_MAX);
    argv[argc] = NULL;

    show_output(true);
    int rows, cols;
    ui_term_size(app.out, &rows, &cols);
    struct winsize ws = { .ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols };
    int master, slave;
    if (openpty(&master, &slave, NULL, NULL, &ws) < 0) {
        ide_error("open a terminal for", main_file, errno);
        return;
    }
    setenv("TERM", "xterm-16color", 1);
    pid_t pid = spawn_lua(slave, lua, argv);
    int err = errno;
    if (pid > 0 && tcsetpgrp(slave, pid) < 0)
        fprintf(stderr, "ide: tcsetpgrp %d: %s\n", (int)pid, strerror(errno));
    close(slave);
    if (pid < 0) {
        close(master);
        ide_error("run", lua, err);
        return;
    }

    if (config_on("clear_output")) {
        ui_term_clear_scrollback(app.out);
        out_text("\x1b[2J\x1b[H");
    } else {
        out_text("\r\n");
    }
    char head[IDE_PATH_MAX + 24];
    snprintf(head, sizeof head, "\x1b[90m\xe2\x96\xb6 %s\x1b[0m\r\n", main_file);
    out_text(head);
    ide_errscan_reset(run.scan);
    run.err[0] = run.err_path[0] = '\0';
    run.err_line = 0;
    run.master = master;
    run.child = pid;
    run.stopping = false;
    run.watch = ui_watch_fd(master, POLLIN, on_master, NULL);
    ui_widget_focus(app.out);
    ide_refresh();
}

// ---- Go to Error ---------------------------------------------------------------------------

void ide_run_goto_error(void)
{
    if (run.err_line <= 0)
        return;
    char path[IDE_PATH_MAX * 2];
    const char *p = run.err_path;
    while (p[0] == '.' && p[1] == '/')
        p += 2;
    if (p[0] == '/')
        snprintf(path, sizeof path, "%s", p);
    else
        snprintf(path, sizeof path, "%s/%s", app.root, p);
    ide_tab_open_quiet(path);
    ide_file *f = ide_tab_editor();
    if (f == NULL || strcmp(f->path, path) != 0)
        return;   // the open failed (a box said why) or it is not text
    ui_code_set_cursor(f->page, (ui_code_pos){ run.err_line - 1, 0 });
    ui_widget_focus(f->page);
    ide_refresh();
}
