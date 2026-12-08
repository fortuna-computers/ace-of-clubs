// The Start menu's items (wm.h; task 9.1.2): the menu read from the
// start.menu files (wm_startmenu.c's rules), the programs it launches and
// reaps, About, kshell, Quit GUI, Restart and Turn off.
//
// A launched program gets the WM's environment and current directory, an
// empty stdin (a pipe whose write end is closed at once), the WM's stderr
// as its stdout and stderr, and a process group of its own (Ctrl-C at the
// terminal isn't for it). The WM ends the ones still running when it quits.
#include "wm.h"

#include <ace.h>
#include <ace/proc.h>
#include <ace/wifi.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define FILE_MAX 16384                 // bytes read of a start.menu, as system.conf
#define LAUNCHED_MAX 16                // the kernel's process table

extern char **environ;

static const char *const menu_files[] = { "/sys/etc/start.menu", "/sd/etc/start.menu" };
static wm_start_menu sm;               // the last one read: its command lines
static int launched[LAUNCHED_MAX];
static int nlaunched;
static int app_pid = -1;               // the last start_open_app launch

// ---- The menu ----------------------------------------------------------------

// A whole file (up to FILE_MAX bytes) into a new buffer; NULL when it's
// missing (or can't be read: logged).
static char *read_file(const char *path, size_t *len)
{
    *len = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        if (errno != ENOENT)
            wm_log("%s: %s", path, strerror(errno));
        return NULL;
    }
    char *buf = malloc(FILE_MAX);
    ssize_t n = 0;
    while (buf != NULL && *len < FILE_MAX && (n = read(fd, buf + *len, FILE_MAX - *len)) > 0)
        *len += (size_t)n;
    if (n < 0)
        wm_log("%s: %s", path, strerror(errno));
    if (*len == FILE_MAX)
        wm_log("%s: over %d bytes; the rest left out", path, FILE_MAX);
    close(fd);
    return buf;
}

static void log_line(void *ctx, const char *line)
{
    (void)ctx;
    wm_log("%s", line);
}

wm_menu *start_menu_read(void)
{
    wm_start_file f[2];
    char *text[2];
    for (int i = 0; i < 2; i++) {
        size_t len;
        text[i] = read_file(menu_files[i], &len);
        f[i] = (wm_start_file){ menu_files[i], text[i], len };
    }
    wm_start_free(&sm);
    int r = wm_start_build(&sm, f, 2, !wm_session, log_line, NULL);
    free(text[0]);
    free(text[1]);
    if (r != 0) {
        wm_log("no memory for the Start menu");
        return NULL;
    }
    return parts_menu_of(sm.items, sm.n, "the Start menu");
}

// ---- Launching -----------------------------------------------------------------

static void couldnt_start(const char *what, const char *why)
{
    char line[96];
    snprintf(line, sizeof line, "Couldn't start %s: %s", what, why);
    const char *lines[] = { line };
    dialog_open("Start menu", lines, 1, NULL, "OK", NULL);
}

// Starts command; its pid, or -1 (logged, and the dialog shown).
static int launch(const char *command)
{
    char line[WM_START_COMMAND_MAX + 1], why[96];
    snprintf(line, sizeof line, "%s", command);
    char *argv[WM_START_ARGS_MAX + 1];
    if (wm_start_split(line, argv, why, sizeof why) < 0) {
        wm_log("start.menu: \"%s\": %s; not started", command, why);
        couldnt_start(command, why);
        return -1;
    }
    start_reap();
    if (nlaunched == LAUNCHED_MAX) {
        couldnt_start(argv[0], "too many programs");
        return -1;
    }
    int p[2];
    if (pipe(p) < 0) {
        wm_log("couldn't start %s: pipe: %s", argv[0], strerror(errno));
        couldnt_start(argv[0], strerror(errno));
        return -1;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[0], 0);   // reads give end of file
    posix_spawn_file_actions_adddup2(&fa, 2, 1);
    posix_spawn_file_actions_adddup2(&fa, 2, 2);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    pid_t pid;
    int r = posix_spawn(&pid, argv[0], &fa, &at, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(p[0]);
    close(p[1]);
    if (r != 0) {
        wm_log("couldn't start %s: %s", argv[0], strerror(r));
        couldnt_start(argv[0], strerror(r));
        return -1;
    }
    launched[nlaunched++] = pid;
    wm_log("started pid %d: %s", pid, command);
    return pid;
}

static void forget(int pid, int status)
{
    for (int i = 0; i < nlaunched; i++) {
        if (launched[i] == pid) {
            launched[i] = launched[--nlaunched];
            break;
        }
    }
    wm_log("pid %d exited (%d)", pid, WEXITSTATUS(status));
}

void start_reap(void)
{
    int status;
    pid_t pid;
    while (nlaunched > 0 && (pid = waitpid(-1, &status, WNOHANG)) > 0)
        forget(pid, status);
}

void start_end_all(void)
{
    start_reap();
    while (nlaunched > 0) {
        int pid = launched[0], status = 0;
        wm_log("ending pid %d", pid);
        kill(pid, SIGKILL);   // waits for it to stop (2 s at most)
        if (waitpid(pid, &status, 0) != pid)
            status = 0;
        forget(pid, status);
    }
}

// ---- The fixed items -------------------------------------------------------------

static void about(void)
{
    char version[32], up[32], ip[32], procs[32];
    snprintf(version, sizeof version, "ABI version %d", ACE_API_VERSION);
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    wm_uptime_text((long)now.tv_sec, up, sizeof up);
    ace_wifi_status_t st;
    if (ace_wifi_status(&st) == 0 && st.state == ACE_WIFI_CONNECTED) {
        char a[16];
        wm_ip_text(st.ip, a, sizeof a);
        snprintf(ip, sizeof ip, "IP %s", a);
    } else {
        snprintf(ip, sizeof ip, "Not connected");
    }
    static ace_proc_info_t list[16];
    int n = ace_proc_list(list, 16), running = 0;
    for (int i = 0; i < n; i++)
        running += list[i].state == ACE_PROC_RUNNING;
    snprintf(procs, sizeof procs, "%d processes", running);
    const char *lines[] = { "Ace of Clubs", version, up, ip, procs };
    dialog_open("About Ace of Clubs", lines, 5, NULL, NULL, NULL);
}

static void quit_now(void)
{
    wm_quit();
}

static void restart_now(void)
{
    wm_log("Restart: restarting the computer");
    ace_reboot();   // returns only on an error
    wm_log("Restart: %s", strerror(errno));
}

static void turn_off_now(void)
{
    wm_log("Turn off: shutting the computer down");
    ace_halt();   // returns only on an error
    wm_log("Turn off: %s", strerror(errno));
}

static void confirm(const char *title, const char *question, const char *ok, void (*on_ok)(void))
{
    const char *lines[] = { question };
    dialog_open(title, lines, 1, "Cancel", ok, on_ok);
}

void start_open_app(const char *path)
{
    start_reap();
    bool running = false;
    for (int i = 0; i < nlaunched; i++)
        running |= launched[i] == app_pid;
    if (!running || app_pid < 0) {
        app_pid = launch(path);
        return;
    }
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *w = &wm_windows[i];
        if (w->used && !w->popup && w->owner_id == 0 && w->owner != NULL
            && w->owner->pid == app_pid) {
            win_activate(w);
            return;
        }
    }
    wm_log("%s is starting", path);
}

void start_pick(uint16_t id)
{
    switch (id) {
    case WM_START_ABOUT:
        about();
        return;
    case WM_START_KSHELL:
        wm_log("kshell from the Start menu");
        ace_kshell();   // the WM recovers when the card comes back (wm.c)
        return;
    case WM_START_QUIT:
        start_reap();
        if (nlaunched == 0) {
            wm_log("Quit GUI: quitting");
            wm_quit();
        } else {
            char q[64];
            snprintf(q, sizeof q, "Quit the GUI? %d program%s will be closed.", nlaunched,
                     nlaunched == 1 ? "" : "s");
            confirm("Quit GUI", q, "Quit", quit_now);
        }
        return;
    case WM_START_RESTART:
        confirm("Restart", "Restart the computer?", "Restart", restart_now);
        return;
    case WM_START_TURN_OFF:
        confirm("Turn off", "Turn off the computer?", "Turn off", turn_off_now);
        return;
    }
    const char *command = wm_start_command(&sm, id);
    if (command != NULL)
        launch(command);   // the pid isn't needed
}
