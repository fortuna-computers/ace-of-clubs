// The Start menu's items (wm.h; task 9.1.2): the menu read from the
// start.menu files (wm_startmenu.c's rules), the programs it launches and
// reaps, About, Quit GUI, Restart and Turn off.
//
// A launched program gets the WM's environment and current directory, an
// empty stdin (a pipe whose write end is closed at once), the WM's stderr
// as its stdout and stderr, and a process group of its own (Ctrl-C at the
// terminal isn't for it). The WM ends the ones still running when it quits.
#include <sys/utsname.h>
#include "wm.h"
#include "wm_saver.h"
#include "wm_art_data.h"
#include "art.h"

#define ABOUT_W 72   // the art sheet's about_card (fixed by art/ui/sheet.txt)
#define ABOUT_H 105

#include <ace.h>
#include <ace/proc.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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
static bool quiet_start;               // launch() only logs (the screen saver)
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
    if (quiet_start)
        return;   // the screen saver: logged, no dialog
    char line[96];
    snprintf(line, sizeof line, "Couldn't start %s: %s", what, why);
    const char *lines[] = { line };
    dialog_open("Start menu", lines, 1, NULL, "OK", NULL, 0, 0, -1);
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
    wm_saver_gone(pid);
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

// The screen saver (task 9.29b): /sd/scrsavers/<name> when it exists, else
// /sys/scrsavers/<name>. Its pid, or -1 (logged; no dialog).
int start_screensaver(const char *name)
{
    if (!wm_saver_name_ok(name)) {
        wm_log("screensaver: bad name \"%s\"", name);
        return -1;
    }
    char path[WM_START_COMMAND_MAX];
    struct stat st;
    snprintf(path, sizeof path, "/sd/scrsavers/%s", name);
    if (stat(path, &st) != 0)
        snprintf(path, sizeof path, "/sys/scrsavers/%s", name);
    quiet_start = true;
    int pid = launch(path);
    quiet_start = false;
    if (pid >= 0)
        wm_log("screensaver: started pid %d: %s", pid, path);
    else
        wm_log("screensaver: couldn't start %s", path);
    return pid;
}

// ---- The fixed items -------------------------------------------------------------

// The card's picture (the art sheet's about_card) is uploaded on every open: kshell or a
// full-screen game may have emptied the card's memory, and recover() doesn't know this slot.
static int upload_about_card(void)
{
    static int slot = -1;
    static uint8_t fvb[9 + (ABOUT_W + 1) / 2 * ABOUT_H];
    if (slot < 0)
        slot = wm_slot_alloc(&wm_images, WM_SELF);
    if (slot < 0) {
        wm_log("no image slot for the About card");
        return -1;
    }
    int len = art_fvb(&ART_ABOUT_CARD, 0, fvb, sizeof fvb);
    if (len < 0) {
        wm_log("the About card: %s", strerror(errno));
        return -1;
    }
    uint8_t cmd[16 + sizeof fvb];
    int k = fc_delete_image(cmd, sizeof cmd, (uint16_t)slot);
    k += fc_upload_image(cmd + k, sizeof cmd - (size_t)k, (uint16_t)slot, fvb, (uint32_t)len);
    wm_card_write(cmd, (size_t)k);
    return slot;
}

static void about(void)
{
    // The version line comes from uname(): release and "<git hash> <build date>".
    static char version[sizeof(struct utsname) + 16];
    struct utsname u;
    if (uname(&u) == 0) {
        snprintf(version, sizeof version, "Version %s (%s)", u.release, u.version);
    } else {
        wm_log("About: uname: %s", strerror(errno));
        snprintf(version, sizeof version, "Version unknown");
    }
    const char *lines[] = { "Ace of Clubs", version, "by Andre Wagner",
                            "https://github.com/fortuna-computers/ace-of-clubs" };
    dialog_open("About Ace of Clubs", lines, 4, NULL, NULL, NULL, ABOUT_W, ABOUT_H, upload_about_card());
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
    dialog_open(title, lines, 1, "Cancel", ok, on_ok, 0, 0, -1);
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
