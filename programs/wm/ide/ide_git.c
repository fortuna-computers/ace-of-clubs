// ide_git.c -- the Git menu and its two toolbar buttons (task 14.24e): Commit + Push, Pull and
// Status run /sys/sh/git in the output pane, like Play (ide_run.c), so git's own output and
// its credential prompt show there. `git status --porcelain` runs on a pipe instead, to find
// out whether there is anything to commit and which files a pull left in conflict.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ide.h"
#include "ide_util.h"

#define GIT "/sys/sh/git"
#define STATUS_MAX (64 * 1024)   // porcelain output kept; a longer list is cut (only read for conflicts)
#define MSG_MAX 256

void ide_git_check(void)
{
    char p[IDE_PATH_MAX + 8];
    struct stat st;
    app.git = app.open && (size_t)snprintf(p, sizeof p, "%s/.git", app.root) < sizeof p
              && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
    ui_widget_show(app.b_commit, app.conf.toolbar && app.git);
    ui_widget_show(app.b_pull, app.conf.toolbar && app.git);
    ide_refresh();
}

// `git status --porcelain` in the project folder: its output, NUL-ended (free it), or NULL
// when it couldn't run or failed (a box said why).
static char *porcelain(void)
{
    int fd[2];
    if (pipe(fd) != 0) {
        ide_error("run", GIT " status", errno);
        return NULL;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    char *argv[] = { GIT, "status", "--porcelain", NULL };
    pid_t pid = ide_spawn(argv, &fa, false);
    int err = errno;
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        ide_error("run", GIT, err);
        return NULL;
    }
    char *out = malloc(STATUS_MAX + 1);
    size_t n = 0;
    for (;;) {   // read to the end even when out is full or missing, so git never blocks
        char sink[256];
        char *dst = out != NULL && n < STATUS_MAX ? out + n : sink;
        size_t room = out != NULL && n < STATUS_MAX ? STATUS_MAX - n : sizeof sink;
        ssize_t r = read(fd[0], dst, room);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        if (dst != sink)
            n += (size_t)r;
    }
    close(fd[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    if (out == NULL) {
        ide_error("run", GIT " status", ENOMEM);
        return NULL;
    }
    out[n] = '\0';
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        char t[96];
        snprintf(t, sizeof t, "git status failed (exit %d)",
                 WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
        fprintf(stderr, "ide: %s in %s\n", t, app.root);
        ui_message_box_run(app.win, "IDE", t, UI_MB_OK | UI_MB_ERROR);
        free(out);
        return NULL;
    }
    return out;
}

static void on_git_end(int code)
{
    (void)code;
    ide_git_check();
}

static bool blank(const char *s)
{
    for (; *s != '\0'; s++)
        if (*s != ' ' && *s != '\t')
            return false;
    return true;
}

void ide_git_commit_push(void)
{
    if (!app.open || !app.git || !ide_run_free("Stop the program?", ide_git_commit_push))
        return;
    if (!ide_tab_save_all())
        return;
    char *st = porcelain();
    if (st == NULL)
        return;
    bool nothing = st[0] == '\0';
    free(st);
    if (nothing) {
        ui_message_box_run(app.win, "IDE", "Nothing to commit.", UI_MB_OK | UI_MB_INFO);
        return;
    }
    // The input box can't grey OK while the text is empty: refuse an empty message and ask again.
    char msg[MSG_MAX] = "";
    for (;;) {
        char init[MSG_MAX];
        snprintf(init, sizeof init, "%s", msg);
        if (ui_input_box_run(app.win, "Commit + Push", "Commit message:", init, 0, msg, sizeof msg)
            != UI_ID_OK)
            return;
        if (!blank(msg))
            break;
        ui_message_box_run(app.win, "IDE", "The commit message is empty.", UI_MB_OK | UI_MB_INFO);
    }
    ide_seq seq;
    ide_seq_init(&seq, IDE_SEQ_GIT);
    char *add[] = { GIT, "add", "-A", NULL };
    char *commit[] = { GIT, "commit", "-m", msg, NULL };
    char *push[] = { GIT, "push", NULL };
    if (ide_seq_push(&seq, "add", add) != 0 || ide_seq_push(&seq, "commit", commit) != 0
        || ide_seq_push(&seq, "push", push) != 0) {
        int err = errno;
        ide_seq_free(&seq);
        ide_error("run", GIT, err);
        return;
    }
    ide_run_start(&seq, on_git_end);
}

// Open the files a pull left in conflict (porcelain UU, AA, DU, UD) in tabs.
static void open_conflicts(void)
{
    char *st = porcelain();
    if (st == NULL)
        return;
    for (char *line = st, *next; *line != '\0'; line = next) {
        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = '\0';
        else
            next = line + strlen(line);
        const char *rel = ide_porcelain_conflict(line);
        char path[IDE_PATH_MAX];
        struct stat s;
        if (rel != NULL && (size_t)snprintf(path, sizeof path, "%s/%s", app.root, rel) < sizeof path
            && stat(path, &s) == 0 && S_ISREG(s.st_mode)) {
            fprintf(stderr, "ide: conflict in %s: opening it\n", path);
            ide_tab_open_quiet(path);
        }
    }
    free(st);
}

static void on_pull_end(int code)
{
    ide_git_check();
    if (!app.open)
        return;
    ide_tree_refresh();
    ide_tabs_reload_changed();
    if (code > 0)   // a pull with conflicts exits 1; stopped (-1): don't run git again
        open_conflicts();
}

void ide_git_pull(void)
{
    if (!app.open || !app.git || !ide_run_free("Stop the program?", ide_git_pull))
        return;
    ide_tab_save_all();
    for (int i = 0; i < ide_tab_count(); i++) {
        ide_file *f = ide_tab_at(i);
        if (f->view == IDE_VIEW_EDITOR && ui_code_modified(f->page)) {
            ui_message_box_run(app.win, "IDE", "Pull needs every file saved: a file could not be saved.",
                               UI_MB_OK | UI_MB_ERROR);
            return;
        }
    }
    ide_seq seq;
    ide_seq_init(&seq, IDE_SEQ_GIT);
    char *pull[] = { GIT, "pull", NULL };
    if (ide_seq_push(&seq, "pull", pull) != 0) {
        ide_error("run", GIT, errno);
        return;
    }
    ide_run_start(&seq, on_pull_end);
}

void ide_git_status(void)
{
    if (!app.open || !app.git || !ide_run_free("Stop the program?", ide_git_status))
        return;
    ide_seq seq;
    ide_seq_init(&seq, IDE_SEQ_GIT);
    char *status[] = { GIT, "status", NULL };
    if (ide_seq_push(&seq, "status", status) != 0) {
        ide_error("run", GIT, errno);
        return;
    }
    ide_run_start(&seq, on_git_end);
}
