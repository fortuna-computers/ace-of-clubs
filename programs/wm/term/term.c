// term: a terminal in a window (task 9.3a). Opens a window with the terminal
// widget (sdk/ui/ui_term.h), runs a command on a pseudo-terminal (sh by
// default) and shows what it prints; the keys typed go to it. Needs the window
// manager.
//
//   term [-g ROWSxCOLS] [command [args...]]
//
// Settings, in the [term] section of system.conf: font (built-in 0-4 or the path of an .fvf file), fg and
// bg (card colors 0-15), cursor_color (0-15), cursor_shape (block, underline,
// bar), cursor_blink (yes, no), scrollback (lines kept, 0-100000), inset_h
// (empty chars at the left, 0-20), inset_v (empty lines above and
// below, 0-20). Edit >
// Settings... edits them for the window and saves them.
//
// The window closing hangs the pty up (the command gets SIGHUP, sh end of
// file); the command ending closes the window. term exits with the command's
// status.
#include <ace/audio.h>
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"
#include "term_settings.h"
#include "wm_client.h"
#include "term_settings_ui.h"
#include "ui_font.h"
#include "ui_term.h"

extern char **environ;

#define DEFAULT_ROWS 25
#define DEFAULT_COLS 80
#define MAX_CELLS 500           // as the widget
#define READ_MAX 4096
#define HANGUP_WAIT_MS 2000     // after the window closed: the command's time to end
#define SELF "/sys/wm/term"
#define MAX_SIBLINGS 16

enum { MENU_NEW = 1, MENU_CLOSE, MENU_COPY, MENU_PASTE, MENU_SELECT_ALL, MENU_CLEAR_SCROLLBACK, MENU_SETTINGS };

// The slot and cell size of cfg's font, to size the window before the widget exists. A font
// that does not load shows as font 0 (ui_font_load logs why).
static int font_slot(const ts_config *cfg, int *cell_w, int *cell_h)
{
    int slot = ui_font_load(cfg->font);
    if (slot < 0 || ui_font_cell(slot, cell_w, cell_h) != 0) {
        slot = 0;
        ui_font_cell(0, cell_w, cell_h);
    }
    return slot;
}

static struct {
    ui_window *win;
    ui_widget *term;
    int win_w, win_h;     // the window's client size
    int master;
    pid_t child;
    ts_config cfg;        // what the window shows now (the dialog edits a copy)
    bool reaped;          // the child was waited for
    int status;           // its wait status
    pid_t siblings[MAX_SIBLINGS];   // terminals started by File > New Terminal
} app = { .master = -1 };

static void usage(void)
{
    fprintf(stderr, "usage: term [-g ROWSxCOLS] [command [args...]]\n");
}

// "ROWSxCOLS", both 1..MAX_CELLS.
static bool parse_size(const char *s, int *rows, int *cols)
{
    char *end;
    long r = strtol(s, &end, 10);
    if (end == s || *end != 'x')
        return false;
    s = end + 1;
    long c = strtol(s, &end, 10);
    if (end == s || *end != '\0')
        return false;
    if (r < 1 || c < 1 || r > MAX_CELLS || c > MAX_CELLS)
        return false;
    *rows = (int)r;
    *cols = (int)c;
    return true;
}

static int config_int(const char *key, int dflt, int max)
{
    char buf[ACE_CONFIG_VALUE_MAX + 1];
    char *end;
    if (ace_config_get("term", key, "", buf, sizeof buf) != 0 || buf[0] == '\0')
        return dflt;
    long v = strtol(buf, &end, 10);
    if (*end != '\0' || v < 0 || v > max) {
        fprintf(stderr, "term: [term] %s = %s: want 0..%d, using %d\n", key, buf, max, dflt);
        return dflt;
    }
    return (int)v;
}

// [term] font: "0".."4" or the absolute path of an .fvf file (ui_font.h); else "0", with a warning.
static void config_font(char *out, size_t size)
{
    char buf[ACE_CONFIG_VALUE_MAX + 1];
    snprintf(out, size, "0");
    if (ace_config_get("term", "font", "", buf, sizeof buf) != 0 || buf[0] == '\0')
        return;
    bool builtin = buf[0] >= '0' && buf[0] <= '4' && buf[1] == '\0';
    if ((builtin || buf[0] == '/') && strlen(buf) < size)
        memcpy(out, buf, strlen(buf) + 1);   // (not snprintf: the buffers differ in size)
    else
        fprintf(stderr, "term: [term] font = %s: want 0..4 or a font file path, using 0\n", buf);
}

// A word from a fixed list: its index, or dflt (with a warning) when it is something else.
static int config_word(const char *key, const char *const *words, int dflt)
{
    char buf[ACE_CONFIG_VALUE_MAX + 1];
    if (ace_config_get("term", key, "", buf, sizeof buf) != 0 || buf[0] == '\0')
        return dflt;
    for (int i = 0; words[i] != NULL; i++)
        if (strcmp(buf, words[i]) == 0)
            return i;
    fprintf(stderr, "term: [term] %s = %s: want %s, using %s\n", key, buf, words[0], words[dflt]);
    return dflt;
}

// ---- The command -----------------------------------------------------------------

static pid_t spawn_command(int slave, const char *path, char *const argv[])
{
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_adddup2(&fa, slave, fd);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);   // its own group: the pty's foreground job
    pid_t pid;
    int err = posix_spawn(&pid, path, &fa, &at, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (err != 0) {
        fprintf(stderr, "term: can't run %s: %s\n", path, strerror(err));
        return -1;
    }
    return pid;
}

// Poll for the command's end for up to ms. True once it is reaped.
static bool wait_child(int ms)
{
    for (int waited = 0; !app.reaped; waited += 50) {
        if (waitpid(app.child, &app.status, WNOHANG) == app.child)
            app.reaped = true;
        else if (waited >= ms)
            break;
        else
            nanosleep(&(struct timespec){ .tv_nsec = 50 * 1000000L }, NULL);
    }
    return app.reaped;
}

// The pty is gone: reap the command. One that ignores that and keeps running
// is killed, so a blocking wait can never hang the window invisibly.
static void child_ended(void)
{
    if (app.reaped || app.child <= 0)
        return;
    if (wait_child(HANGUP_WAIT_MS))
        return;
    fprintf(stderr, "term: pid %d still running after the pty closed: SIGKILL\n", (int)app.child);
    kill(app.child, SIGKILL);
    if (waitpid(app.child, &app.status, 0) == app.child)
        app.reaped = true;
    else
        fprintf(stderr, "term: waitpid %d: %s\n", (int)app.child, strerror(errno));
}

// The window closed: hang the pty up, give the command a moment, then SIGHUP
// and, failing that, SIGKILL.
static void hang_up(void)
{
    if (app.master >= 0)
        close(app.master);
    app.master = -1;
    if (app.reaped || app.child <= 0)
        return;
    if (!wait_child(HANGUP_WAIT_MS)) {
        fprintf(stderr, "term: pid %d did not end after the hang-up: SIGHUP\n", (int)app.child);
        kill(app.child, SIGHUP);
    }
    child_ended();
}

// ---- Events ----------------------------------------------------------------------

static void on_master(int fd, short revents, void *user)
{
    (void)revents;
    (void)user;
    char buf[READ_MAX];
    ssize_t n = read(fd, buf, sizeof buf);
    if (n > 0) {
        ui_term_write(app.term, buf, (size_t)n);
        return;
    }
    if (n < 0 && (errno == EAGAIN || errno == EINTR))
        return;
    if (n < 0 && errno != EIO)
        fprintf(stderr, "term: read: %s\n", strerror(errno));
    // End of file or EIO: every slave fd is closed, the command is gone.
    child_ended();
    ui_widget_destroy(app.win);
}

static void on_input(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_term_data *d = arg;
    size_t done = 0;
    while (done < d->len) {
        ssize_t n = write(app.master, d->bytes + done, d->len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno != EIO)   // EIO: the command is gone, on_master will see it
                fprintf(stderr, "term: write: %s\n", strerror(errno));
            return;
        }
        done += (size_t)n;
    }
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    struct winsize ws = { 0 };
    int rows, cols;
    ui_term_size(w, &rows, &cols);
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;
    if (ioctl(app.master, TIOCSWINSZ, &ws) < 0)
        fprintf(stderr, "term: TIOCSWINSZ %dx%d: %s\n", rows, cols, strerror(errno));
}

// The widget already flashes; the sound is the program's part. No audio is not an error here.
static void on_bell(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    ace_beep();
}

static void on_title(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    ui_window_set_title(app.win, arg);
}

// The inset's empty space, in pixels.
static void inset_px(const ts_config *cfg, int *x, int *y)
{
    int cw, ch;
    font_slot(cfg, &cw, &ch);
    *x = cfg->inset_h * cw;
    *y = cfg->inset_v * ch;
}

// The terminal fills the window: it draws the inset itself, so its scroll bar
// stays on the window's right edge.
static void layout(int w, int h)
{
    app.win_w = w;
    app.win_h = h;
    ui_widget_move(app.term, 0, 0, w, h);
}

static void on_window_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

static void new_terminal(void)
{
    // A closed terminal is a zombie until its opener waits for it: do it now.
    int free_slot = -1;
    for (int i = 0; i < MAX_SIBLINGS; i++) {
        if (app.siblings[i] != 0 && waitpid(app.siblings[i], NULL, WNOHANG) == app.siblings[i])
            app.siblings[i] = 0;
        if (app.siblings[i] == 0 && free_slot < 0)
            free_slot = i;
    }
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    char *argv[] = { "term", NULL };
    pid_t pid;
    int err = posix_spawn(&pid, SELF, NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    if (err != 0)
        fprintf(stderr, "term: can't run %s: %s\n", SELF, strerror(err));
    else if (free_slot >= 0)
        app.siblings[free_slot] = pid;   // none free: it stays a zombie until term ends
}

// ---- Settings (Edit > Settings...) ----------------------------------------------------

static bool is_maximized(void)
{
    wm_client_info clients[8];
    wm_window_info wins[32];
    int nc = 0, nw = 0;
    if (wm_list(clients, 8, &nc, wins, 32, &nw) < 0)
        return false;
    for (int i = 0; i < nw && i < 32; i++)
        if (wins[i].id == ui_window_id(app.win))
            return wins[i].maximized;
    return false;
}

// Show cfg in this window. A new font or inset keeps rows x cols by asking for a new
// window size (the widget follows in on_window_resized); a maximized window
// keeps its size and shows other rows x cols.
static void apply_settings(const ts_config *cfg)
{
    bool size_changed = strcmp(cfg->font, app.cfg.font) != 0 || cfg->inset_h != app.cfg.inset_h
                        || cfg->inset_v != app.cfg.inset_v;
    int rows, cols;
    ui_term_size(app.term, &rows, &cols);
    app.cfg = *cfg;
    int cw, ch;
    ui_widget_set_font(app.term, font_slot(cfg, &cw, &ch));
    ui_term_set_colors(app.term, cfg->fg, cfg->bg);
    ui_term_set_cursor(app.term, cfg->cursor_color, cfg->cursor_shape, cfg->cursor_blink);
    ui_term_set_scrollback(app.term, cfg->scrollback);
    int ix, iy;
    inset_px(cfg, &ix, &iy);
    ui_term_set_inset(app.term, ix, iy);
    if (size_changed && !is_maximized()) {
        ui_size px = ui_term_pixels(app.term, rows, cols);
        ui_window_resize(app.win, px.w, px.h);   // the widgets follow in on_window_resized
    } else {
        layout(app.win_w, app.win_h);   // a maximized window keeps its size: rows x cols change
    }
}

// Write each key to [term] (new terminals read them). One message for all
// the failures: the window keeps the new settings.
static void save_settings(const ts_config *cfg)
{
    char num[9][12];
    const struct { const char *key; const char *value; } keys[] = {
        { "font", cfg->font }, { "fg", NULL }, { "bg", NULL }, { "cursor_color", NULL },
        { "cursor_shape", ts_shape_names[cfg->cursor_shape] },
        { "cursor_blink", ts_yesno_names[cfg->cursor_blink ? 0 : 1] }, { "scrollback", NULL },
        { "inset_h", NULL }, { "inset_v", NULL },
    };
    const int ints[] = { 0, cfg->fg, cfg->bg, cfg->cursor_color, 0, 0, cfg->scrollback,
                         cfg->inset_h, cfg->inset_v };
    char err[160] = "";
    int failed = 0;
    for (int i = 0; i < 9; i++) {
        const char *value = keys[i].value;
        if (value == NULL) {
            ts_format_int(ints[i], num[i], sizeof num[i]);
            value = num[i];
        }
        if (ace_config_set("term", keys[i].key, value) < 0 && failed++ == 0)
            snprintf(err, sizeof err, "Can't save [term] %s: %s", keys[i].key, strerror(errno));
    }
    if (failed > 0) {
        fprintf(stderr, "term: %d settings not saved: %s\n", failed, err);
        ui_message_box_run(app.win, "Terminal Settings",
                           "The settings are used in this window, but could not be saved.\n"
                           "Is the SD card in?", UI_MB_ERROR);
    }
}

static void edit_settings(void)
{
    ts_config cfg = app.cfg;
    if (term_settings_run(app.win, &cfg) != UI_ID_OK)
        return;
    apply_settings(&cfg);
    save_settings(&cfg);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case MENU_NEW:
        new_terminal();
        break;
    case MENU_CLOSE:
        ui_widget_destroy(app.win);
        break;
    case MENU_COPY:
        ui_widget_edit(app.term, UI_EDIT_COPY);
        break;
    case MENU_PASTE:
        ui_widget_edit(app.term, UI_EDIT_PASTE);
        break;
    case MENU_SELECT_ALL:
        ui_widget_edit(app.term, UI_EDIT_SELECT_ALL);
        break;
    case MENU_CLEAR_SCROLLBACK:
        ui_term_clear_scrollback(app.term);
        break;
    case MENU_SETTINGS:
        edit_settings();
        break;
    }
}

// ---- Main ------------------------------------------------------------------------

int main(int argc, char **argv)
{
    int rows = DEFAULT_ROWS, cols = DEFAULT_COLS;
    int first = 1;
    if (argc > 1 && strcmp(argv[1], "-g") == 0) {
        if (argc < 3 || !parse_size(argv[2], &rows, &cols)) {
            usage();
            return 2;
        }
        first = 3;
    }
    char *default_cmd[] = { "sh", NULL };
    char **cmd = default_cmd;
    const char *path = "/sys/sh/sh";
    if (first < argc) {
        cmd = &argv[first];
        path = cmd[0];   // no search: the command is a path
    }
    app.cfg = (ts_config){
        .fg = config_int("fg", 15, 15),
        .bg = config_int("bg", 0, 15),
        .cursor_color = config_int("cursor_color", 6, 15),
        .cursor_shape = config_word("cursor_shape", ts_shape_names, 0),
        .cursor_blink = config_word("cursor_blink", ts_yesno_names, 0) == 0,
        .scrollback = config_int("scrollback", 1000, TS_SCROLLBACK_MAX),
        .inset_h = config_int("inset_h", 0, TS_INSET_MAX),
        .inset_v = config_int("inset_v", 0, TS_INSET_MAX),
    };
    config_font(app.cfg.font, sizeof app.cfg.font);

    if (ui_init() != 0) {
        fprintf(stderr, "term: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    int ix, iy;
    inset_px(&app.cfg, &ix, &iy);
    int cw, ch;
    int font = font_slot(&app.cfg, &cw, &ch);
    app.win = ui_window_new("Terminal", cols * cw + UI_SCROLL_SIZE + 2 * ix,
                            rows * ch + 2 * iy, UI_RESIZABLE);
    app.term = app.win != NULL ? ui_term_new(app.win, 0, 0, rows, cols) : NULL;
    if (app.term == NULL) {
        fprintf(stderr, "term: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_widget_set_font(app.term, font);
    ui_term_set_colors(app.term, app.cfg.fg, app.cfg.bg);
    ui_term_set_cursor(app.term, app.cfg.cursor_color, app.cfg.cursor_shape, app.cfg.cursor_blink);
    ui_term_set_scrollback(app.term, app.cfg.scrollback);
    ui_term_set_inset(app.term, ix, iy);
    ui_size px = ui_term_pixels(app.term, rows, cols);
    layout(px.w, px.h);

    static const wm_menu_item menu[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, MENU_NEW, 0, 0, "New Terminal" },
        { 1, 0, MENU_CLOSE, 0, 0, "Close" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, MENU_COPY, WM_MOD_CTRL | WM_MOD_SHIFT, 'C', "Copy" },
        { 1, 0, MENU_PASTE, WM_MOD_CTRL | WM_MOD_SHIFT, 'V', "Paste" },
        { 1, 0, MENU_SELECT_ALL, 0, 0, "Select All" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, MENU_CLEAR_SCROLLBACK, 0, 0, "Clear Scrollback" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, MENU_SETTINGS, 0, 0, "Settings..." },
    };
    ui_window_set_menu(app.win, menu, sizeof menu / sizeof menu[0]);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_window_resized, NULL);
    ui_widget_focus(app.term);

    int slave;
    struct winsize ws = { .ws_row = (unsigned short)rows, .ws_col = (unsigned short)cols };
    if (openpty(&app.master, &slave, NULL, NULL, &ws) < 0) {
        fprintf(stderr, "term: openpty: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    setenv("TERM", "xterm-16color", 1);
    app.child = spawn_command(slave, path, cmd);
    // Its group is the pty's foreground job: Ctrl-C and the hang-up reach it
    // (sh does this for its own jobs; a plain program never would).
    if (app.child > 0 && tcsetpgrp(slave, app.child) < 0)
        fprintf(stderr, "term: tcsetpgrp %d: %s\n", (int)app.child, strerror(errno));
    close(slave);
    if (app.child < 0) {
        close(app.master);
        ui_exit();
        return 127;
    }
    ui_on(app.term, UI_TERM_INPUT, on_input, NULL);
    ui_on(app.term, UI_TERM_RESIZED, on_resized, NULL);
    ui_on(app.term, UI_TERM_TITLE, on_title, NULL);
    ui_on(app.term, UI_TERM_BELL, on_bell, NULL);
    ui_watch_fd(app.master, POLLIN, on_master, NULL);

    ui_run();
    ui_exit();
    hang_up();
    if (!app.reaped)
        return 1;
    return WIFEXITED(app.status) ? WEXITSTATUS(app.status) : 128 + WTERMSIG(app.status);
}
