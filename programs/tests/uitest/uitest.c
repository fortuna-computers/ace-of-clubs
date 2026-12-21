// uitest: checks the widget library (sdk/ui, task 9.2.1 on) against the real
// window manager: what the host tests (sdk/ui/test/) can't, since they use
// a fake WM. Needs the graphics card, and no WM running: it starts /sys/wm/wm
// itself, with its log in uitest.log (sh has no 2>), and kills it at the
// end. Prints one line per failed check and a summary.
// uitest hold: a window with a widget; runs until killed.
// uitest drag: two lists and a tree to drag selected rows between (task 9.9a), by hand;
// prints each drag event; Ctrl copies, otherwise move. Runs until closed.
// uitest loadbench: times the parse and the layout of synthetic HTML pages (needs a running WM).
// uitest areabench: times ui_area_replace on a 64 KB area (needs a running WM).
// uitest clip: the clipboard through ui_clip_* against a running WM (task
// 9.2.13): 3000 bytes set and read back, then empty; prints "ok" or what
// failed, and leaves the clipboard empty.
#include <ace/config.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <ui.h>
#include <ui_code.h>
#include <ui_view.h>
#include <unistd.h>
#include <wm_client.h>

extern char **environ;

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s (errno %d %s)\n", __LINE__,   \
                    #cond, errno, strerror(errno));                         \
        }                                                                   \
    } while (0)

#define LOG "uitest.log"

static int wm_pid;

// ---- Helpers ------------------------------------------------------------

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static void sleep_ms(int ms)
{
    usleep((useconds_t)ms * 1000);
}

static int spawn(const char *path, char *const argv[], int out)
{
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (out >= 0) {
        posix_spawn_file_actions_adddup2(&fa, out, 1);
        posix_spawn_file_actions_adddup2(&fa, out, 2);
    }
    int pid;
    int err = posix_spawn(&pid, path, &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    return err == 0 ? pid : -1;
}

static int wait_code(int pid)
{
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static bool file_has(const char *path, const char *text)
{
    static char buf[16384];
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    buf[n > 0 ? n : 0] = '\0';
    return strstr(buf, text) != NULL;
}

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static wm_client_info clients[16];
static wm_window_info windows[64];
static int nclients, nwindows;

static bool list(void)
{
    return wm_list(clients, 16, &nclients, windows, 64, &nwindows) == 0;
}

static wm_client_info *client_of(int pid)
{
    for (int i = 0; i < nclients && i < 16; i++) {
        if (clients[i].pid == pid)
            return &clients[i];
    }
    return NULL;
}

static wm_window_info *window_titled(const char *title)
{
    for (int i = 0; i < nwindows && i < 64; i++) {
        if (strcmp(windows[i].title, title) == 0)
            return &windows[i];
    }
    return NULL;
}

static int windows_of(int pid)
{
    int n = 0;
    for (int i = 0; i < nwindows && i < 64; i++)
        n += windows[i].owner == pid;
    return n;
}

// Dispatch for ms.
static void pump(int ms)
{
    for (long end = now_ms() + ms; now_ms() < end;) {
        struct pollfd p = { .fd = ui_fd(), .events = POLLIN };
        int t = ui_next_timeout();
        int left = (int)(end - now_ms());
        poll(&p, 1, t >= 0 && t < left ? t : left);
        ui_dispatch();
    }
}

// ---- A probe widget ---------------------------------------------------------

typedef struct {
    int paints, themes;
} probe;

static int probe_proc(ui_widget *w, int msg, void *arg)
{
    probe *p = ui_widget_data(w);
    int ww, hh;
    switch (msg) {
    case UI_MSG_PAINT:
        p->paints++;
        ui_widget_rect(w, NULL, NULL, &ww, &hh);
        ui_draw_bevel(w, 0, 0, ww, hh, false);
        ui_draw_text(w, 3, 3, "uitest", ui_color(UI_COLOR_TEXT), -1);
        ui_draw_focus(w, 1, 1, ww - 2, hh - 2);
        return 1;
    case UI_MSG_THEME:
        p->themes++;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- Modes ------------------------------------------------------------------

static int child_hold(void)
{
    if (ui_init() < 0)
        return 2;
    ui_window *win = ui_window_new("uitest hold", 120, 60, 0);
    if (win == NULL || ui_widget_new(win, probe_proc, 5, 5, 80, 24, sizeof(probe)) == NULL)
        return 3;
    ui_run();
    ui_exit();
    return 0;
}

static ui_widget *drag_lists[2], *drag_tree;

// The tree is a target only: outlines the node under the pointer and
// expands folders (their "contents" are two made-up children) on hover.
static void drag_tree_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    ui_drag *d = arg;
    switch (event) {
    case UI_DRAG_OVER:
        d->effect = d->mods & UI_MOD_CTRL ? UI_DROP_COPY : UI_DROP_MOVE;
        ui_tree_set_drop_node(w, ui_tree_node_at(w, d->x, d->y));
        ui_list_set_drop_row(drag_lists[0], -1);
        ui_list_set_drop_row(drag_lists[1], -1);
        break;
    case UI_DROP: {
        ui_tree_node *n = ui_tree_node_at(w, d->x, d->y);
        printf("tree: drop effect %d on %s\n", d->effect, n != NULL ? ui_tree_text(w, n) : "(none)");
        ui_tree_set_drop_node(w, NULL);
        break;
    }
    case UI_EXPAND:
        printf("tree: expand %s\n", ui_tree_text(w, arg));
        ui_tree_add(w, arg, "sub 1", 0);
        ui_tree_add(w, arg, "sub 2", 0);
        break;
    }
    fflush(stdout);
}

static void drag_event(ui_widget *w, int event, void *arg, void *user)
{
    ui_widget *other = user;
    ui_drag *d = arg;
    const char *name = ui_widget_text(w);
    switch (event) {
    case UI_DRAG_BEGIN:
        d->accept = true;
        printf("%s: begin\n", name);
        break;
    case UI_DRAG_OVER:
        d->effect = d->mods & UI_MOD_CTRL ? UI_DROP_COPY : UI_DROP_MOVE;
        if (d->source == w)
            d->effect = UI_DROP_NONE;   // not onto itself
        ui_list_set_drop_row(w, d->effect == UI_DROP_NONE ? -1 : ui_list_row_at(w, d->x, d->y));
        ui_list_set_drop_row(other, -1);
        ui_tree_set_drop_node(drag_tree, NULL);
        break;
    case UI_DROP:
        printf("%s: drop effect %d on row %d\n", name, d->effect, ui_list_row_at(w, d->x, d->y));
        ui_list_set_drop_row(w, -1);
        break;
    case UI_DRAG_END:
        printf("%s: end effect %d\n", name, d->effect);
        ui_list_set_drop_row(w, -1);
        ui_list_set_drop_row(other, -1);
        ui_tree_set_drop_node(drag_tree, NULL);
        break;
    case UI_ACTIVATE:
        printf("%s: activate row %d\n", name, ui_list_current(w));
        break;
    }
    fflush(stdout);
}

static int child_drag(void)
{
    if (ui_init() < 0)
        return 2;
    ui_window *win = ui_window_new("uitest drag", 450, 180, 0);
    ui_widget *a = ui_list_new(win, 8, 8, 130, 160, UI_LIST_MULTI);
    ui_widget *b = ui_list_new(win, 148, 8, 130, 160, UI_LIST_MULTI);
    ui_widget *t = ui_tree_new(win, 288, 8, 154, 160);
    if (a == NULL || b == NULL || t == NULL)
        return 3;
    for (int i = 0; i < 12; i++) {
        char s[16];
        snprintf(s, sizeof s, "folder %d", i);
        ui_tree_node *n = ui_tree_add(t, NULL, s, i);
        if (i % 2 == 0)
            ui_tree_set_expandable(t, n, true);
    }
    drag_tree = t;
    drag_lists[0] = a;
    drag_lists[1] = b;
    ui_on(t, UI_DRAG_OVER, drag_tree_event, NULL);
    ui_on(t, UI_DROP, drag_tree_event, NULL);
    ui_on(t, UI_EXPAND, drag_tree_event, NULL);
    ui_widget_set_text(a, "left");
    ui_widget_set_text(b, "right");
    for (int i = 0; i < 20; i++) {
        char s[16];
        snprintf(s, sizeof s, "left %d", i);
        ui_list_add(a, s, i);
        snprintf(s, sizeof s, "right %d", i);
        ui_list_add(b, s, i);
    }
    ui_widget *both[2] = { a, b };
    for (int i = 0; i < 2; i++) {
        ui_widget *w = both[i];
        ui_on(w, UI_DRAG_BEGIN, drag_event, both[1 - i]);
        ui_on(w, UI_DRAG_OVER, drag_event, both[1 - i]);
        ui_on(w, UI_DROP, drag_event, both[1 - i]);
        ui_on(w, UI_DRAG_END, drag_event, both[1 - i]);
        ui_on(w, UI_ACTIVATE, drag_event, both[1 - i]);
    }
    ui_run();
    ui_exit();
    return 0;
}

// One clipboard round trip: text set, read back equal. false: printed why.
static bool clip_round_trip(const char *text)
{
    size_t n = strlen(text);
    if (ui_clip_set_text(text, n) < 0)
        return false;   // ui_clip_* log their errors
    char *back = ui_clip_text();
    if (back == NULL)
        return false;
    bool same = strcmp(back, text) == 0;
    if (!same)
        fprintf(stderr, "uitest clip: set %zu bytes, read back %zu different ones\n", n,
                strlen(back));
    free(back);
    return same;
}

static int child_clip(void)
{
    if (ui_init() < 0)
        return 2;
    static char text[3001];
    for (int i = 0; i < 3000; i++)
        text[i] = (char)('a' + i % 26);
    text[1500] = '\n';
    bool ok = clip_round_trip(text) && clip_round_trip("");
    ui_exit();
    printf("%s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

// uitest areabench (task 9.4d1): a measurement, not a check. A text area with
// 64 KB of text (80-byte lines); 20 ui_area_replace calls inserting one
// character in the middle, each followed by a dispatch that flushes the paint.
static int bench_once(bool wrap)
{
    ui_window *win = ui_window_new("uitest areabench", 400, 300, 0);
    ui_widget *area = win != NULL ? ui_area_new(win, 5, 5, 380, 280, wrap ? 0 : UI_AREA_NOWRAP)
                                  : NULL;
    if (area == NULL)
        return -1;
    ui_area_set_max_length(area, 0);
    static char text[65 * 1024];
    size_t n = 0;
    for (int line = 0; n + 81 < 64 * 1024; line++) {
        int len = snprintf(text + n, 81, "%04d ", line);
        for (; len < 79; len++)
            text[n + len] = (char)('a' + len % 26);
        text[n + 79] = '\n';
        n += 80;
    }
    text[n] = '\0';
    ui_widget_set_text(area, text);
    ui_dispatch();
    long start = now_ms();
    for (int i = 0; i < 20; i++) {
        if (ui_area_replace(area, n / 2, n / 2, "x") < 0)
            return -1;
        ui_dispatch();
    }
    long ms = (now_ms() - start) / 20;
    printf("areabench: %ld ms per edit (wrap %s)\n", ms, wrap ? "on" : "off");
    ui_widget_destroy(win);
    ui_dispatch();
    return 0;
}

static int child_areabench(void)
{
    if (ui_init() < 0)
        return 2;
    int r = bench_once(true);
    if (r == 0)
        r = bench_once(false);
    ui_exit();
    return r == 0 ? 0 : 1;
}


static int loaded_n, loaded_err = -1;

static void loaded_cb(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    if (event == UI_LOADED) {
        loaded_n++;
        loaded_err = *(int *)arg;
    }
}

// uitest loadbench (task 18.16.5a): a measurement, not a check. Synthetic HTML of 100, 200,
// 500 and 1000 KB (paragraphs, headings, a table, links); prints the parse and layout times.
static char *bench_page(size_t kb)
{
    size_t cap = kb * 1024 + 4096, n = 0;
    char *p = malloc(cap);
    if (p == NULL)
        return NULL;
    n += snprintf(p + n, cap - n, "<html><head><title>bench</title></head><body>");
    for (int i = 0; n + 1200 < kb * 1024; i++) {
        n += snprintf(p + n, cap - n, "<h2>Section %d</h2>", i);
        n += snprintf(p + n, cap - n,
                      "<p>Lorem ipsum <b>dolor</b> sit amet, <a href=\"/wiki/Page_%d\">link %d</a>, "
                      "consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et "
                      "dolore magna aliqua. Ut enim ad minim veniam, quis nostrud exercitation "
                      "ullamco laboris nisi ut aliquip ex ea commodo consequat.</p>", i, i);
        if (i % 10 == 0)
            n += snprintf(p + n, cap - n,
                          "<table><tr><th>A</th><th>B</th><th>C</th></tr>"
                          "<tr><td>one %d</td><td>two</td><td><a href=\"/x%d\">three</a></td></tr>"
                          "<tr><td>four</td><td>five</td><td>six</td></tr></table>", i, i);
    }
    n += snprintf(p + n, cap - n, "</body></html>");
    return p;
}

static int child_loadbench(void)
{
    if (ui_init() < 0)
        return 2;
    ui_window *win = ui_window_new("uitest loadbench", 400, 300, 0);
    ui_widget *v = win != NULL ? ui_view_new(win, 0, 0, 390, 290, 0) : NULL;
    if (v == NULL)
        return 1;
    static const size_t sizes[] = { 100, 200, 500, 1000 };
    for (size_t i = 0; i < 4; i++) {
        char *page = bench_page(sizes[i]);
        if (page == NULL) {
            printf("loadbench %zu KB: no memory\n", sizes[i]);
            continue;
        }
        long t0 = now_ms();
        int r = ui_view_set_html(v, page, strlen(page), NULL);
        long t1 = now_ms();
        ui_dispatch();
        long t2 = now_ms();
        printf("loadbench %zu KB set_html %d: %ld ms, first paint %ld ms\n", sizes[i], r, t1 - t0,
               t2 - t1);
        // The same through the worker: how long the main loop stalls, and the time to UI_LOADED.
        loaded_n = 0;
        ui_on(v, UI_LOADED, loaded_cb, NULL);
        t0 = now_ms();
        long worst = 0, last = t0;
        r = ui_view_load_html(v, page, strlen(page), NULL);
        while (r == 0 && loaded_n == 0 && now_ms() < t0 + 20000) {
            ui_dispatch();
            sleep_ms(5);
            long t = now_ms();
            worst = t - last > worst ? t - last : worst;
            last = t;
        }
        printf("loadbench %zu KB load_html %d: %ld ms to UI_LOADED (err %d), main loop stalled at most %ld ms\n",
               sizes[i], r, now_ms() - t0, loaded_err, worst);
        free(page);
    }
    ui_widget_destroy(win);
    ui_dispatch();
    ui_exit();
    return 0;
}

// ---- Checks -------------------------------------------------------------------

static void test_start(void)
{
    errno = 0;
    CHECK(ui_init() == -1 && errno == ENOENT);   // no WM yet
    int log = open(LOG, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    CHECK(log >= 0);
    char *argv[] = { "wm", NULL };
    wm_pid = spawn("/sys/wm/wm", argv, log);
    close(log);
    CHECK(wm_pid > 0);
    long end = now_ms() + 5000;
    while (!file_has(LOG, "wm: running") && now_ms() < end)
        sleep_ms(50);
    CHECK(file_has(LOG, "wm: running"));
    CHECK(ui_init() == 0);
    CHECK(ui_fd() >= 0);
}

static probe *probe_of(ui_widget *w)
{
    return ui_widget_data(w);
}

static void test_windows(void)
{
    ui_window *win = ui_window_new("uitest one", 200, 100, 0);
    CHECK(win != NULL && ui_window_id(win) > 0);
    ui_widget *a = ui_widget_new(win, probe_proc, 10, 10, 100, 24, sizeof(probe));
    ui_widget *box = ui_widget_new(win, probe_proc, 10, 40, 60, 30, sizeof(probe));
    ui_widget *clipped = ui_widget_new(box, probe_proc, 30, 10, 60, 30, sizeof(probe));
    CHECK(a != NULL && box != NULL && clipped != NULL);
    pump(300);
    CHECK(a && probe_of(a)->paints >= 1 && probe_of(clipped)->paints >= 1);
    CHECK(wm_sync() == 0);   // every batch reached the card

    CHECK(ui_window_set_title(win, "uitest renamed") == 0);
    wm_menu_item items[] = { { .depth = 0, .label = "File" },
                             { .depth = 1, .id = 1, .label = "Quit" } };
    CHECK(ui_window_set_menu(win, items, 2) == 0);
    ui_window *two = ui_window_new("uitest two", 100, 50, UI_RESIZABLE);
    CHECK(two != NULL);
    pump(200);
    CHECK(wm_sync() == 0 && list());
    wm_window_info *w1 = window_titled("uitest renamed");
    wm_window_info *w2 = window_titled("uitest two");
    CHECK(w1 != NULL && w1->menus && w1->fixed && w1->motion && w1->r.w == 200);
    CHECK(w2 != NULL && !w2->fixed);
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->windows == 2 && me->dropped == 0);   // nothing refused

    CHECK(ui_widget_destroy(two) == 0);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 1);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 0);
}

// The label, the buttons and a circle reach the card, and the WM refuses
// nothing.
static int circle_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_PAINT) {
        ui_draw_circle(w, 10, 10, 8, ui_color(UI_COLOR_TEXT), true);
        ui_draw_circle(w, 10, 10, 9, ui_color(UI_COLOR_TEXT), false);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

static void test_widgets(void)
{
    ui_window *win = ui_window_new("uitest widgets", 240, 120, 0);
    CHECK(win != NULL);
    ui_widget *label = ui_label_new(win, 10, 10, 0, 0, "A label\nof two lines");
    ui_widget *ok = ui_button_new(win, 10, 50, 0, 0, "OK");
    ui_widget *off = ui_button_new(win, 90, 50, 0, 0, "Disabled");
    ui_widget *circle = ui_widget_new(win, circle_proc, 200, 10, 21, 21, 0);
    CHECK(label && ok && off && circle);
    if (!ok)
        return;
    ui_window_set_default(win, ok);
    ui_widget_enable(off, false);
    ui_label_set_align(label, UI_ALIGN_CENTER);
    int w, h;
    ui_widget_rect(ok, NULL, NULL, &w, &h);
    CHECK(w == 64 && h == ui_font_height(ok) + 8);
    pump(300);
    CHECK(ui_widget_set_text(ok, "A longer caption") == 0);
    pump(300);
    CHECK(wm_sync() == 0 && list());
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// Check boxes and radio buttons (9.2.4) drawn against the real WM and card.
static void test_toggles(void)
{
    ui_window *win = ui_window_new("uitest toggles", 240, 120, 0);
    CHECK(win != NULL);
    ui_widget *check = ui_check_new(win, 10, 10, 0, 0, "Check me");
    ui_widget *off = ui_check_new(win, 10, 40, 0, 0, "Disabled");
    ui_widget *g1 = ui_widget_new(win, ui_default_proc, 120, 5, 100, 50, 0);
    ui_widget *g2 = ui_widget_new(win, ui_default_proc, 120, 60, 100, 50, 0);
    ui_widget *a = ui_radio_new(g1, 0, 0, 0, 0, "One");
    ui_widget *b = ui_radio_new(g1, 0, 22, 0, 0, "Two");
    ui_widget *c = ui_radio_new(g2, 0, 0, 0, 0, "Red");
    CHECK(check && off && g1 && g2 && a && b && c);
    if (!c)
        return;
    ui_check_set(check, true);
    ui_widget_enable(off, false);
    ui_radio_set(b);
    ui_radio_set(c);
    pump(300);
    CHECK(ui_check_get(check) && ui_radio_selected(g1) == b && ui_radio_selected(g2) == c);
    ui_radio_set(a);
    CHECK(ui_widget_set_text(check, "A longer caption") == 0);
    pump(300);
    CHECK(wm_sync() == 0);
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// Text fields (9.2.5) drawn against the real WM and card; the max-length
// refusal. The editing is host-tested.
static void test_fields(void)
{
    ui_window *win = ui_window_new("uitest fields", 240, 100, 0);
    CHECK(win != NULL);
    ui_widget *a = ui_field_new(win, 10, 10, 0, 0);
    ui_widget *pass = ui_field_new(win, 10, 40, 0, 0);
    ui_widget *off = ui_field_new(win, 10, 70, 0, 0);
    CHECK(a && pass && off);
    if (!off)
        return;
    CHECK(ui_widget_set_text(a, "A long enough text to scroll past the field's edge") == 0);
    CHECK(ui_field_select(a, 2, 6) == 0);
    size_t s, e;
    CHECK(ui_field_selection(a, &s, &e) == 0 && s == 2 && e == 6);
    CHECK(ui_field_set_password(pass, true) == 0);
    CHECK(ui_widget_set_text(pass, "secret") == 0);
    CHECK(ui_widget_set_text(off, "disabled") == 0);
    ui_widget_enable(off, false);
    CHECK(ui_field_set_max_length(pass, 4) == 0 && strcmp(ui_widget_text(pass), "secr") == 0);
    errno = 0;
    CHECK(ui_widget_set_text(pass, "12345") == -1 && errno == EINVAL);   // refused, logged
    CHECK(strcmp(ui_widget_text(pass), "secr") == 0);
    pump(700);   // a few blinks of the cursor
    CHECK(wm_sync() == 0);
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// Scrollbars (9.2.6) drawn against the real WM and card, and an arrow held
// long enough to repeat. The behavior is host-tested.
static void test_scrolls(void)
{
    ui_window *win = ui_window_new("uitest scrollbars", 240, 120, 0);
    CHECK(win != NULL);
    ui_widget *h = ui_scroll_new(win, 10, 10, 200, 0, false);
    ui_widget *v = ui_scroll_new(win, 214, 10, 0, 100, true);
    ui_widget *off = ui_scroll_new(win, 10, 40, 100, 0, false);
    CHECK(h && v && off);
    if (!off)
        return;
    CHECK(ui_scroll_set(h, 0, 500, 50, 120) == 0 && ui_scroll_value(h) == 120);
    CHECK(ui_scroll_set(v, 0, 10, 10, 0) == 0);   // nothing to scroll
    CHECK(ui_scroll_set_value(h, 1000) == 0 && ui_scroll_value(h) == 450);
    ui_widget_enable(off, false);
    pump(100);
    CHECK(wm_sync() == 0);
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// List boxes (9.2.7) drawn against the real WM and card: 200 rows in a single
// and a multiple list, scrolled with ui_list_show. The behavior is host-tested.
static void test_lists(void)
{
    ui_window *win = ui_window_new("uitest lists", 300, 150, 0);
    CHECK(win != NULL);
    ui_widget *single = ui_list_new(win, 10, 10, 130, 130, 0);
    ui_widget *multi = ui_list_new(win, 150, 10, 130, 130, UI_LIST_MULTI);
    CHECK(single && multi);
    if (!multi)
        return;
    char text[32];
    for (int i = 0; i < 200; i++) {
        snprintf(text, sizeof text, "Row number %d", i);
        CHECK(ui_list_add(single, text, i) == i);
        ui_list_add(multi, text, i);
    }
    CHECK(ui_list_count(single) == 200 && ui_list_data(single, 150) == 150);
    CHECK(ui_list_select(single, 150, true) == 0 && ui_list_show(single, 150) == 0);
    CHECK(ui_list_select(multi, 3, true) == 0 && ui_list_select(multi, 7, true) == 0);
    CHECK(ui_list_show(multi, 199) == 0 && ui_list_show(multi, 0) == 0);
    CHECK(ui_list_selected(single) == 150 && ui_list_selected(multi) == 3);
    pump(100);
    CHECK(wm_sync() == 0);
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    CHECK(ui_list_remove(single, 0) == 0 && ui_list_clear(multi) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// The tree view (9.2.17b) drawn against the real WM and card: three
// levels, a lazy node filled in UI_EXPAND, a selection shown by
// ui_tree_show, a removal. The behavior is host-tested.
static int tree_expands;

static void tree_fill(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    tree_expands++;
    for (int i = 0; i < 3; i++)
        ui_tree_add(w, arg, "lazy child", i);
}

static void test_tree(void)
{
    ui_window *win = ui_window_new("uitest tree", 300, 150, 0);
    CHECK(win != NULL);
    ui_widget *t = ui_tree_new(win, 10, 10, 280, 130);
    CHECK(t != NULL);
    if (t == NULL)
        return;
    ui_on(t, UI_EXPAND, tree_fill, NULL);
    // Icons (9.2.17c): a 8x8 image from a slot the program uploaded.
    uint8_t fvb[9 + 4 * 8] = { 'F', 'B', 1, 8, 0, 8, 0, 255, 0 };
    memset(fvb + 9, 0x37, sizeof fvb - 9);
    int slot = wm_image_alloc();
    CHECK(slot >= 0 && wm_upload(slot, fvb, sizeof fvb) == 0);
    CHECK(ui_tree_set_icon_size(t, 8, 8) == 0);
    ui_tree_node *last = NULL;
    char text[32];
    for (int i = 0; i < 20; i++) {
        snprintf(text, sizeof text, "Folder %d", i);
        ui_tree_node *top = ui_tree_add(t, NULL, text, i);
        CHECK(top != NULL && ui_tree_set_icon(t, top, slot) == 0);
        for (int j = 0; top != NULL && j < 3; j++) {
            ui_tree_node *mid = ui_tree_add(t, top, "Sub", j);
            last = ui_tree_add(t, mid, "Leaf", j);
        }
    }
    CHECK(last != NULL && ui_tree_child_count(t, NULL) == 20);
    ui_tree_node *lazy = ui_tree_child(t, NULL, 1);
    CHECK(ui_tree_remove_children(t, lazy) == 0 && ui_tree_set_expandable(t, lazy, true) == 0);
    CHECK(ui_tree_expand(t, lazy, true) == 0 && tree_expands == 1);
    CHECK(ui_tree_child_count(t, lazy) == 3 && ui_tree_is_expanded(t, lazy));
    CHECK(ui_tree_expand(t, ui_tree_child(t, NULL, 0), true) == 0);
    CHECK(ui_tree_select(t, last) == 0 && ui_tree_show(t, last) == 0);
    CHECK(ui_tree_selected(t) == last && ui_tree_is_expanded(t, ui_tree_parent(t, last)));
    pump(100);
    CHECK(wm_sync() == 0);
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    ui_tree_node *parent = ui_tree_parent(t, last);
    CHECK(ui_tree_remove(t, last) == 0 && ui_tree_selected(t) == parent);   // its only child: the parent
    CHECK(ui_tree_remove_children(t, NULL) == 0 && ui_tree_selected(t) == NULL);
    pump(100);
    CHECK(wm_sync() == 0);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0 && wm_image_free(slot) == 0);
}

// A drop-down opens its list as a popup window of this program, and closes it.
static void test_dropdown(void)
{
    ui_window *win = ui_window_new("uitest dropdown", 200, 100, 0);
    CHECK(win != NULL);
    ui_widget *dd = ui_dropdown_new(win, 10, 10, 0, 0);
    CHECK(dd != NULL);
    if (!dd)
        return;
    for (int i = 0; i < 12; i++) {
        char text[24];
        snprintf(text, sizeof text, "Choice %d", i);
        CHECK(ui_list_add(dd, text, i) == i);
    }
    pump(100);
    CHECK(wm_sync() == 0 && list());
    int before = windows_of(getpid());
    CHECK(ui_dropdown_open(dd, true) == 0 && ui_dropdown_is_open(dd));
    pump(100);
    CHECK(wm_sync() == 0 && list());
    int popups = 0;
    for (int i = 0; i < nwindows && i < 64; i++)
        popups += windows[i].owner == getpid() && windows[i].popup;
    CHECK(popups == 1 && windows_of(getpid()) == before + 1);
    CHECK(ui_dropdown_open(dd, false) == 0 && !ui_dropdown_is_open(dd));
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == before);
    wm_client_info *me = client_of(getpid());
    CHECK(me != NULL && me->dropped == 0);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// Group box, image, progress bar (task 9.2.10): drawn against the real WM
// (nothing refused), an image from a slot the program uploaded, a busy bar
// and a bar destroyed while busy (its timer must go with it).
static void test_group_image_progress(void)
{
    ui_window *win = ui_window_new("uitest group", 240, 200, 0);
    CHECK(win != NULL);
    uint8_t fvb[9 + 4 * 8] = { 'F', 'B', 1, 8, 0, 8, 0, 255, 0 };
    memset(fvb + 9, 0x37, sizeof fvb - 9);
    int slot = wm_image_alloc();
    CHECK(slot >= 0 && wm_upload(slot, fvb, sizeof fvb) == 0);
    ui_widget *g = ui_group_new(win, 10, 10, 220, 180, "Group");
    ui_widget *im = ui_image_new(g, 10, 20, 40, 30, slot, 8, 8);
    CHECK(g && im && ui_image_set_frame(im, true) == 0);
    ui_widget *bar = ui_progress_new(g, 10, 60, 200, 18);
    ui_widget *busy = ui_progress_new(g, 10, 90, 200, 18);
    CHECK(bar && busy);
    if (!bar || !busy)
        return;
    CHECK(ui_progress_set_text(bar, true) == 0 && ui_progress_set(bar, 42) == 0);
    CHECK(ui_progress_set_busy(busy, true) == 0);
    pump(300);   // the busy block moves
    CHECK(wm_sync() == 0);
    wm_client_info *me = (list(), client_of(getpid()));
    CHECK(me != NULL && me->dropped == 0);
    CHECK(ui_widget_destroy(busy) == 0);
    pump(200);   // the timer is gone: nothing paints a freed widget
    CHECK(wm_sync() == 0);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0 && wm_image_free(slot) == 0);
}

// Slider (11.9a): drawn against the real WM (nothing refused) and the API's
// errors; the behavior is host-tested.
static void test_slider(void)
{
    ui_window *win = ui_window_new("uitest slider", 240, 80, 0);
    CHECK(win != NULL);
    ui_widget *sl = ui_slider_new(win, 10, 10, 200, 24);
    CHECK(sl != NULL);
    if (!sl)
        return;
    CHECK(ui_slider_value(sl) == 0);
    CHECK(ui_slider_set_range(sl, -50, 50) == 0 && ui_slider_set(sl, 20) == 0);
    CHECK(ui_slider_value(sl) == 20);
    CHECK(ui_slider_set(sl, 99) == 0 && ui_slider_value(sl) == 50);
    CHECK(ui_slider_set_step(sl, 5) == 0);
    errno = 0;
    CHECK(ui_slider_set_range(sl, 3, 3) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ui_slider_set_step(sl, 0) == -1 && errno == EINVAL);
    errno = 0;
    CHECK(ui_slider_new(win, 0, 0, 0, 10) == NULL && errno == EINVAL);
    pump(100);
    CHECK(wm_sync() == 0);
    wm_client_info *me = (list(), client_of(getpid()));
    CHECK(me != NULL && me->dropped == 0);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// Text areas (9.2.11) drawn against the real WM: no batch refused; the cap
// of a log under 200 appends. The behavior is host-tested.
static void test_areas(void)
{
    ui_window *win = ui_window_new("uitest areas", 400, 200, 0);
    CHECK(win != NULL);
    ui_widget *wrap = ui_area_new(win, 10, 10, 180, 120, 0);
    ui_widget *nowrap = ui_area_new(win, 200, 10, 180, 120, UI_AREA_NOWRAP);
    ui_widget *log = ui_area_new(win, 10, 140, 370, 50, 0);
    CHECK(wrap && nowrap && log);
    if (!log)
        return;
    CHECK(ui_widget_set_text(wrap, "A text that wraps at the edge of the area, and\tuses tabs.\n\nSecond paragraph.") == 0);
    CHECK(ui_widget_set_text(nowrap, "One very long line that runs past the edge of the area and needs a horizontal bar\nshort") == 0);
    CHECK(ui_area_select(wrap, 2, 10) == 0);
    CHECK(ui_area_set_readonly(log, true) == 0 && ui_area_set_max_length(log, 1024) == 0);
    char line[32];
    for (int i = 0; i < 200; i++) {
        snprintf(line, sizeof line, "log line %d\n", i);
        CHECK(ui_area_append(log, line) == 0);
    }
    const char *text = ui_widget_text(log);
    size_t len = strlen(text);
    CHECK(len <= 1024 && len > 0);
    CHECK(strncmp(text, "log line ", 9) == 0);               // starts at a line start
    CHECK(len >= 1 && text[len - 1] == '\n' && strstr(text, "log line 199\n") != NULL);
    pump(700);   // a few blinks of the cursor
    CHECK(wm_sync() == 0);
    wm_client_info *me = (list(), client_of(getpid()));
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// The hex view (task 9.16a1): data, selection, Copy and the limit against
// the real WM and card, nothing refused.
static void test_hex(void)
{
    ui_window *win = ui_window_new("uitest hex", 600, 160, 0);
    CHECK(win != NULL);
    ui_widget *hex = ui_hex_new(win, 10, 10, 0, 0);
    CHECK(hex != NULL);
    if (!hex)
        return;
    uint8_t b[40];
    for (int i = 0; i < 40; i++)
        b[i] = (uint8_t)i;
    CHECK(ui_hex_set_data(hex, b, sizeof b) == 0);
    CHECK(ui_hex_select(hex, 3, 7) == 0);
    size_t s = 0, e = 0;
    CHECK(ui_hex_selection(hex, &s, &e) == 0 && s == 3 && e == 7);
    CHECK(ui_widget_edit(hex, UI_EDIT_COPY) == 1);
    char *clip = ui_clip_text();
    CHECK(clip != NULL && strcmp(clip, "03 04 05 06") == 0);
    free(clip);
    CHECK(ui_hex_set_base(hex, 0x13) == 0);   // painting is a hand check
    CHECK(ui_hex_selection(hex, &s, &e) == 0 && s == 3 && e == 7);
    CHECK(ui_hex_set_max_length(hex, 40) == 0);
    errno = 0;
    CHECK(ui_hex_set_data(hex, b, 41) < 0 && errno == EFBIG);
    // Editing (9.16a2): replace in insert mode shrinks, undo restores, Cut needs insert mode.
    CHECK(ui_hex_set_insert(hex, true) == 0 && ui_hex_insert(hex));
    CHECK(ui_hex_replace(hex, 1, 3, "\xAA", 1) == 0);
    size_t n = 0;
    const uint8_t *d = ui_hex_data(hex, &n);
    CHECK(n == 39 && d[1] == 0xAA && d[2] == 3);
    CHECK(ui_widget_edit(hex, UI_EDIT_UNDO) == 1);
    d = ui_hex_data(hex, &n);
    CHECK(n == 40 && d[1] == 1 && d[2] == 2);
    CHECK(ui_hex_set_insert(hex, false) == 0);
    CHECK(ui_hex_select(hex, 0, 2) == 0 && ui_widget_can_edit(hex, UI_EDIT_CUT) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
    wm_client_info *me = (list(), client_of(getpid()));
    CHECK(me != NULL && me->dropped == 0);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// The code editor (task 9.2.19a2): text, cursor, undo and find against the
// real WM and card, typed keys through the real event path, nothing refused.
static void test_code(void)
{
    ui_window *win = ui_window_new("uitest code", 500, 200, 0);
    CHECK(win != NULL);
    ui_widget *code = ui_code_new(win, 10, 10, 480, 180, 0);
    CHECK(code != NULL);
    if (!code)
        return;
    CHECK(ui_widget_set_text(code, "local function f(a, b)\n\treturn {a[1], b}\nend\n") == 0);
    CHECK(ui_code_line_count(code) == 4);
    size_t len = 0;
    const char *l1 = ui_code_line(code, 1, &len);
    CHECK(l1 != NULL && len == 17 && l1[0] == '\t');
    CHECK(ui_code_set_cursor(code, (ui_code_pos){ 0, 16 }) == 0);   // on '(': a bracket pair
    ui_code_pos p = { -1, -1 };
    CHECK(ui_code_cursor(code, &p) == 0 && p.line == 0 && p.col == 16);
    CHECK(ui_code_insert(code, "x") == 0 && ui_code_modified(code));
    char *t = ui_code_text(code, NULL);
    CHECK(t != NULL && strncmp(t, "local function fx(a", 19) == 0);
    free(t);
    CHECK(ui_code_undo(code) == 1 && !ui_code_modified(code) && ui_code_can_redo(code));
    CHECK(ui_code_find(code, "return", 0) == 1);
    ui_code_pos a, b;
    CHECK(ui_code_selection(code, &a, &b) == 0 && a.line == 1 && a.col == 1 && b.col == 7);
    CHECK(ui_code_replace_all(code, "a", "alpha", UI_CODE_WORD) == 2);
    CHECK(ui_widget_focus(code) == 0);
    pump(700);   // a few blinks, the bracket boxes, the gutter
    CHECK(wm_sync() == 0);
    wm_client_info *me = (list(), client_of(getpid()));
    CHECK(me != NULL && me->dropped == 0);
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// The split (task 9.5b) against the real WM: pane sizes after set_size and a resize.
static void test_split(void)
{
    ui_window *win = ui_window_new("uitest split", 300, 120, 0);
    CHECK(win != NULL);
    ui_widget *s = ui_split_new(win, 0, 0, 204, 100, UI_SPLIT_LEFT_RIGHT);
    CHECK(s != NULL);
    if (!s)
        return;
    int x, y, w, h;
    ui_widget_rect(ui_split_pane(s, 1), &x, &y, &w, &h);
    CHECK(x == 104 && w == 100 && h == 100);
    CHECK(ui_split_set_size(s, 60) == 0 && ui_split_size(s) == 60);
    ui_widget_rect(ui_split_pane(s, 1), &x, &y, &w, &h);
    CHECK(x == 64 && w == 140);
    pump(100);
    CHECK(ui_widget_move(s, 0, 0, 304, 100) == 0);
    ui_widget_rect(ui_split_pane(s, 0), &x, &y, &w, &h);
    CHECK(w == 60);
    ui_widget_rect(ui_split_pane(s, 1), &x, &y, &w, &h);
    CHECK(w == 240);
    CHECK(ui_split_pane(s, 2) == NULL && errno == EINVAL);
    CHECK(ui_widget_destroy(win) == 0);
}

// The tab strip (task 9.5a) against the real WM: counts, selection, removal.
static void test_tabs(void)
{
    ui_window *win = ui_window_new("uitest tabs", 300, 100, 0);
    CHECK(win != NULL);
    ui_widget *t = ui_tabs_new(win, 5, 5, 0);
    CHECK(t != NULL);
    if (!t)
        return;
    CHECK(ui_tabs_add(t, "one", 1) == 0 && ui_tabs_add(t, "two", 2) == 1);
    CHECK(ui_tabs_add(t, "three", 3) == 2 && ui_tabs_count(t) == 3);
    CHECK(ui_tabs_selected(t) == 0 && ui_tabs_select(t, 2) == 0 && ui_tabs_selected(t) == 2);
    CHECK(ui_tabs_set_modified(t, 1, true) == 0 && ui_tabs_set_closable(t, 1, true) == 0);
    pump(100);
    CHECK(ui_tabs_remove(t, 2) == 0 && ui_tabs_selected(t) == 1 && ui_tabs_find(t, 2) == 1);
    CHECK(ui_tabs_remove(t, 9) == -1 && errno == EINVAL);
    CHECK(ui_widget_destroy(win) == 0);
}

// The Markdown view (task 9.2.18c): text, table of contents, scrolling and
// every style drawn against the real WM and card, nothing refused.
static void form_cb(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
}

// 17.3d1: an HTML page in the view: title, anchors (any id), hidden, alignment.
static void test_html(void)
{
    ui_window *win = ui_window_new("uitest html", 300, 200, 0);
    CHECK(win != NULL);
    ui_widget *v = ui_view_new(win, 10, 10, 280, 180, 0);
    CHECK(v != NULL);
    if (!v)
        return;
    static const char page[] =
        "<title> A  page </title><h1>Top</h1><p align=center>centered</p><p hidden>no</p>"
        "<p>1</p><p>2</p><p>3</p><p>4</p><p>5</p><p>6</p><p>7</p><p>8</p><p>9</p><p>10</p>"
        "<p>11</p><p>12</p><p>13</p><p>14</p><p>15</p><p id=low>the end</p>";
    CHECK(ui_view_set_html(v, page, sizeof page - 1, NULL) == 0);
    CHECK(strcmp(ui_view_title(v), "A page") == 0 && ui_view_charset_known(v));
    CHECK(ui_view_scroll(v) == 0);
    CHECK(ui_view_scroll_to_anchor(v, "low") == 0 && ui_view_scroll(v) > 0);
    CHECK(ui_view_scroll_to_anchor(v, "nothing") == -1 && errno == ENOENT);
    CHECK(ui_widget_edit(v, UI_EDIT_SELECT_ALL) == 1 && ui_widget_edit(v, UI_EDIT_COPY) == 1);
    char *copied = ui_clip_text();
    CHECK(copied != NULL && strstr(copied, "centered") != NULL && strstr(copied, "no\n") == NULL);
    free(copied);
    CHECK(ui_view_set_html(v, NULL, 1, NULL) == -1 && errno == EINVAL);
    CHECK(ui_view_set_html(v, "x", 1, "koi8-r") == 0 && !ui_view_charset_known(v));
    CHECK(strcmp(ui_view_title(v), "") == 0);
    // 17.3f: a page of every field kind shows (the fields are child widgets), is replaced
    // by another page and by Markdown (their widgets go), and a UI_FORM callback may be set.
    {
        static const char form[] =
            "<form action=/s method=post><input name=q value='a b'><input type=password name=p>"
            "<input type=checkbox name=c checked><input type=radio name=r value=1><input type=radio name=r value=2>"
            "<select name=s><option>x<option selected>y</select><textarea name=t>t</textarea>"
            "<input type=file name=f><input type=reset><input type=submit name=go></form>";
        ui_on(v, UI_FORM, form_cb, NULL);
        CHECK(ui_view_set_html(v, form, sizeof form - 1, NULL) == 0);
        ui_dispatch();
        CHECK(ui_view_set_html(v, form, sizeof form - 1, NULL) == 0);
        ui_dispatch();
        CHECK(ui_view_set_markdown(v, "plain", 5) == 0);
        ui_dispatch();
    }

    // 17.3d2: the parse + layout time of a generated 1 MB page (paragraphs, links, tables, a
    // 300 KB script), logged for the record (document.md "HTML widget").
    enum { PAGE = 1 << 20, SCRIPT = 300 << 10 };
    char *big = malloc(PAGE + 512);
    CHECK(big != NULL);
    if (big != NULL) {
        size_t n = (size_t)sprintf(big, "<html><head><title>big</title><script>");
        memset(big + n, 'x', SCRIPT);
        n += SCRIPT;
        n += (size_t)sprintf(big + n, "</script></head><body>");
        for (int i = 0; n < PAGE - 400; i++)
            n += (size_t)sprintf(big + n, "<p>Paragraph %d with <b>bold</b> and <a href=\"/p/%d\">a link</a> in it, long enough "
                                          "to wrap on a narrow view.</p>%s", i, i,
                                 i % 40 == 0 ? "<table><tr><th>a<th>b<tr><td>1<td>2<tr><td>3<td>4</table>" : "");
        n += (size_t)sprintf(big + n, "</body></html>");
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        CHECK(ui_view_set_html(v, big, n, NULL) == 0);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        printf("uitest: html page of %zu bytes: %ld ms\n", n,
               (long)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000));
        free(big);
    }
    // 18.16.5a: a page made on the worker thread arrives from the main loop as UI_LOADED.
    {
        loaded_n = 0;
        ui_on(v, UI_LOADED, loaded_cb, NULL);
        static const char lp[] = "<title>Loaded</title><h1>Head</h1><p>text</p>";
        CHECK(ui_view_load_html(v, lp, sizeof lp - 1, NULL) == 0);
        for (long end = now_ms() + 5000; loaded_n == 0 && now_ms() < end; sleep_ms(5))
            ui_dispatch();
        CHECK(loaded_n == 1 && loaded_err == 0 && strcmp(ui_view_title(v), "Loaded") == 0
              && ui_view_heading_count(v) == 1);
    }

    CHECK(ui_widget_destroy(win) == 0);
}

static void test_md(void)
{
    ui_window *win = ui_window_new("uitest markdown", 300, 200, 0);
    CHECK(win != NULL);
    ui_widget *md = ui_view_new(win, 10, 10, 280, 180, 0);
    CHECK(md != NULL);
    if (!md)
        return;
    static const char page[] =
        "# Title\n\nPlain, **bold**, *italic*, ***both***, ~~struck~~, `code`, [a link](#end).\n\n"
        "- item\n  - nested\n- [x] done\n- [ ] todo\n\n> quote\n\n```\ncode block\n```\n\n"
        "| a | b |\n|---|---|\n| 1 | 2 |\n\n---\n\n"
        "## Filler\n\n1\n\n2\n\n3\n\n4\n\n5\n\n6\n\n7\n\n8\n\n9\n\n10\n\n"
        "# The end\n\nlast line\n";
    CHECK(ui_view_set_markdown(md, page, sizeof page - 1) == 0);
    CHECK(ui_view_heading_count(md) == 3);
    const char *anchor = NULL;
    CHECK(ui_view_heading(md, 2, NULL, NULL, &anchor) == 0 && anchor && strcmp(anchor, "the-end") == 0);
    CHECK(ui_view_scroll(md) == 0);
    CHECK(ui_view_scroll_to_anchor(md, "the-end") == 0 && ui_view_scroll(md) > 0);
    CHECK(ui_view_scroll_to_anchor(md, "nothing") == -1 && errno == ENOENT);
    CHECK(ui_view_set_scroll(md, 100000) == 0 && ui_view_scroll(md) > 0);
    CHECK(ui_view_set_scroll(md, 0) == 0 && ui_view_scroll(md) == 0);
    // Select all and copy: the plain text as shown (9.2.18d).
    CHECK(ui_widget_edit(md, UI_EDIT_SELECT_ALL) == 1 && ui_widget_edit(md, UI_EDIT_COPY) == 1);
    char *copied = ui_clip_text();
    static const char head[] = "Title\n\nPlain, bold, italic, both, struck, code, a link.\n\n"
                               "- item\n  - nested\n[x] done\n[ ] todo\n\nquote\n\ncode block\n\n";
    size_t n = copied ? strlen(copied) : 0;
    CHECK(copied != NULL && strncmp(copied, head, sizeof head - 1) == 0);
    CHECK(n >= 9 && strcmp(copied + n - 9, "last line") == 0);
    free(copied);
    pump(100);
    CHECK(wm_sync() == 0);
    wm_client_info *me = (list(), client_of(getpid()));
    CHECK(me != NULL && me->dropped == 0);   // nothing refused
    CHECK(ui_widget_destroy(win) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
}

// Popup menus (task 9.2.9): the WM opens them (its windows aren't listed);
// a second one closes the first (UI_MENU_CLOSED on its widget); refusals.
static int menu_closed[2];

static void on_menu_closed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    menu_closed[(intptr_t)user]++;
}

static void test_popup_menu(void)
{
    ui_window *win = ui_window_new("uitest popup menu", 200, 100, 0);
    CHECK(win != NULL);
    ui_widget *a = ui_label_new(win, 10, 10, 0, 0, "a");
    ui_widget *b = ui_label_new(win, 10, 40, 0, 0, "b");
    CHECK(a != NULL && b != NULL);
    if (!win || !a || !b)
        return;
    ui_on(a, UI_MENU_CLOSED, on_menu_closed, (void *)0);
    ui_on(b, UI_MENU_CLOSED, on_menu_closed, (void *)1);
    pump(100);
    CHECK(wm_sync() == 0 && list());
    int before = nwindows;
    const wm_menu_item items[] = {
        { 0, 0, 1, 0, 0, "Cut" },
        { 0, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 0, WM_MENU_DISABLED, 2, 0, 0, "Paste" },
        { 0, 0, 0, 0, 0, "More" },
        { 1, 0, 3, 0, 0, "Deeper" },
    };
    CHECK(ui_popup_menu(a, 5, 5, items, 5) == 0);
    pump(100);
    CHECK(wm_sync() == 0 && list() && nwindows == before);
    CHECK(!file_has(LOG, "MENU_POPUP"));   // not refused
    CHECK(ui_popup_menu(b, 5, 5, items, 5) == 0);
    pump(200);
    CHECK(menu_closed[0] == 1 && menu_closed[1] == 0);
    // Refused: no items (by the library), a depth-2 item (by the WM, logged).
    errno = 0;
    CHECK(ui_popup_menu(a, 0, 0, items, 0) == -1 && errno == EINVAL);
    const wm_menu_item deep[] = { { 0, 0, 1, 0, 0, "a" }, { 1, 0, 2, 0, 0, "b" },
                                  { 2, 0, 3, 0, 0, "c" } };
    CHECK(ui_popup_menu(a, 0, 0, deep, 3) == 0);
    pump(100);
    CHECK(wm_sync() == 0);
    char line[80];
    snprintf(line, sizeof line, "MENU_POPUP window %d item 2: depth 2 over 1", ui_window_id(win));
    CHECK(file_has(LOG, line));
    CHECK(menu_closed[0] == 1 && menu_closed[1] == 0);   // b's is still open
    wm_client_info *me = list() ? client_of(getpid()) : NULL;
    CHECK(me != NULL && me->dropped == 1);   // the refusal only
    CHECK(ui_widget_destroy(win) == 0);   // its menu goes with it, no DONE
    pump(100);
    CHECK(wm_sync() == 0 && menu_closed[1] == 0);
}

// THEME_GET's table matches the settings; a reload brings THEME_CHANGED.
static void test_theme(void)
{
    uint8_t c[WM_THEME_COLORS_MAX];
    CHECK(wm_theme_get(c, WM_THEME_COLORS_MAX) == WM_COLOR_COUNT);
    char v[16];
    ace_config_get("ui", "face", "15", v, sizeof v);
    CHECK(c[WM_COLOR_FACE] == atoi(v) && ui_color(UI_COLOR_FACE) == atoi(v));
    ace_config_get("ui", "focus", "0", v, sizeof v);
    CHECK(c[WM_COLOR_FOCUS] == atoi(v));
    ace_config_get("wm", "highlight", "3", v, sizeof v);
    CHECK(c[WM_COLOR_HIGHLIGHT] == atoi(v) && ui_color(UI_COLOR_HIGHLIGHT) == atoi(v));
    ace_config_get("wm", "edge", "0", v, sizeof v);
    CHECK(c[WM_COLOR_EDGE] == atoi(v));

    ui_window *win = ui_window_new("uitest theme", 100, 50, 0);
    ui_widget *a = ui_widget_new(win, probe_proc, 5, 5, 50, 20, sizeof(probe));
    pump(200);
    char old[16];
    bool had = ace_config_get("ui", "face", "", old, sizeof old) == 0 && old[0] != '\0';
    CHECK(ace_config_set("ui", "face", "7") == 0);
    CHECK(wm_theme_reload() == 0);
    for (long end = now_ms() + 2000; now_ms() < end && ui_color(UI_COLOR_FACE) != 7;)
        pump(50);
    CHECK(ui_color(UI_COLOR_FACE) == 7 && a != NULL && probe_of(a)->themes == 1);
    if (had)
        ace_config_set("ui", "face", old);
    else
        ace_config_unset("ui", "face");
    CHECK(wm_theme_reload() == 0);
    for (long end = now_ms() + 2000; now_ms() < end && ui_color(UI_COLOR_FACE) == 7;)
        pump(50);
    CHECK(ui_color(UI_COLOR_FACE) != 7);
    ui_widget_destroy(win);
    pump(50);
}

static char order[16];
static long fired_at[3];
static long timers_start;

static void on_timer(int id, void *user)
{
    (void)id;
    int i = (int)(intptr_t)user;
    size_t n = strlen(order);
    order[n] = (char)('a' + i);
    order[n + 1] = '\0';
    fired_at[i] = now_ms() - timers_start;
}

static int pipe_hits;

static void on_pipe(int fd, short revents, void *user)
{
    (void)user;
    char ch;
    if ((revents & POLLIN) && read(fd, &ch, 1) == 1)
        pipe_hits++;
}

static void test_loop(void)
{
    order[0] = '\0';
    timers_start = now_ms();
    ui_timer(120, false, on_timer, (void *)2);
    ui_timer(40, false, on_timer, (void *)0);
    ui_timer(80, false, on_timer, (void *)1);
    pump(300);
    CHECK(strcmp(order, "abc") == 0);
    // On time: never early, late by a tick or so at most.
    CHECK(fired_at[0] >= 40 && fired_at[0] <= 60);
    CHECK(fired_at[1] >= 80 && fired_at[1] <= 100);
    CHECK(fired_at[2] >= 120 && fired_at[2] <= 140);

    int p[2];
    CHECK(pipe(p) == 0);
    int id = ui_watch_fd(p[0], POLLIN, on_pipe, NULL);
    CHECK(id > 0 && write(p[1], "x", 1) == 1);
    pump(50);
    CHECK(pipe_hits == 1);
    CHECK(ui_unwatch_fd(id) == 0);
    close(p[0]);
    close(p[1]);
}

// ---- Dialogs (task 9.2.12a) ------------------------------------------------------

static void end_with_4(int id, void *user)
{
    (void)id;
    ui_dialog_end(user, 4);
}

static void destroy_it(int id, void *user)
{
    (void)id;
    ui_widget_destroy(user);
}

// A dialog over a window: centered on it by the WM, focused, owner set;
// ui_dialog_run returns what a timer ends it with; the owner destroyed in
// a run: ECANCELED.
static void test_dialogs(void)
{
    ui_window *owner = ui_window_new("uitest owner", 300, 200, 0);
    CHECK(owner != NULL);
    pump(200);
    ui_window *d = ui_dialog_new(owner, "uitest dialog", 120, 60, 0);
    CHECK(d != NULL);
    pump(300);
    CHECK(wm_sync() == 0 && list());
    wm_window_info *o = window_titled("uitest owner"), *w = window_titled("uitest dialog");
    CHECK(o != NULL && w != NULL);
    if (o != NULL && w != NULL) {
        CHECK(w->modal && w->owner_window == o->id && w->focused && !o->focused);
        // Same frame insets on both: the client parts share a center.
        CHECK(abs(o->r.x + o->r.w / 2 - (w->r.x + w->r.w / 2)) <= 1
              && abs(o->r.y + o->r.h / 2 - (w->r.y + w->r.h / 2)) <= 1);
    }
    ui_timer(100, false, end_with_4, d);
    CHECK(ui_dialog_run(d) == 4);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 1);

    ui_window *d2 = ui_dialog_new(owner, "uitest dialog 2", 120, 60, 0);
    CHECK(d2 != NULL);
    ui_timer(100, false, destroy_it, owner);
    errno = 0;
    CHECK(ui_dialog_run(d2) == -1 && errno == ECANCELED);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 0);
}

// ---- Message box and input box (task 9.2.12b) ---------------------------------

static void end_with_yes(int id, void *user)
{
    (void)id;
    ui_dialog_end(user, UI_ID_YES);
}

static void end_with_ok(int id, void *user)
{
    (void)id;
    ui_dialog_end(user, UI_ID_OK);
}

static char box_text[64];
static char box_font[128];

static void keep_font(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)arg, (void)user;
    snprintf(box_font, sizeof box_font, "%s", ui_font_dialog_font(w));   // readable inside the callback
}

static void end_with_cancel(int id, void *user)
{
    (void)id;
    ui_dialog_end(user, UI_ID_CANCEL);
}

static void keep_text(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)user;
    const char *t = *(int *)arg == UI_ID_OK ? ui_input_box_text(w) : NULL;
    snprintf(box_text, sizeof box_text, "%s", t != NULL ? t : "");
}

static bool theme_dialog_ok;

// Looks at the theme dialog while it is open, then destroys its owner.
static void probe_theme_dialog(int id, void *user)
{
    (void)id;
    if (wm_sync() == 0 && list()) {
        wm_window_info *o = window_titled("uitest owner"), *w = window_titled("Theme");
        theme_dialog_ok = o != NULL && w != NULL && w->modal && w->owner_window == o->id && w->focused &&
                          w->r.x >= 0 && w->r.y >= 0 && w->r.x + w->r.w <= 640 && w->r.y + w->r.h <= 480;
    }
    ui_widget_destroy(user);
}

// The boxes' size is in a sane range and they are centered over their
// owner; the blocking run returns what ends the box. (The _run forms hide
// the box, so the timers here end boxes made by the async forms, which the
// _run forms are built on; the host tests cover the copy into buf.)
static void test_boxes(void)
{
    ui_window *owner = ui_window_new("uitest owner", 300, 200, 0);
    CHECK(owner != NULL);
    pump(200);
    ui_window *mb = ui_message_box(owner, "uitest box", "Delete the file?\nThis cannot be undone.",
                                   UI_MB_YES_NO | UI_MB_WARNING, NULL, NULL);
    CHECK(mb != NULL);
    pump(300);
    CHECK(wm_sync() == 0 && list());
    wm_window_info *o = window_titled("uitest owner"), *w = window_titled("uitest box");
    CHECK(o != NULL && w != NULL);
    if (o != NULL && w != NULL) {
        CHECK(w->modal && w->owner_window == o->id && w->focused);
        CHECK(w->r.w >= 100 && w->r.w <= 2 * 640 / 3 && w->r.h >= 60 && w->r.h <= 200);
        CHECK(abs(o->r.x + o->r.w / 2 - (w->r.x + w->r.w / 2)) <= 1
              && abs(o->r.y + o->r.h / 2 - (w->r.y + w->r.h / 2)) <= 1);
    }
    ui_timer(100, false, end_with_yes, mb);
    CHECK(ui_dialog_run(mb) == UI_ID_YES);

    ui_window *ib = ui_input_box(owner, "uitest input", "Name:", "initial", 0, keep_text, NULL);
    CHECK(ib != NULL);
    ui_timer(100, false, end_with_ok, ib);
    CHECK(ui_dialog_run(ib) == UI_ID_OK && strcmp(box_text, "initial") == 0);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 1);

    // The font dialog: modal, owned, focused and centered like the message box.
    ui_window *fd = ui_font_dialog(owner, "uitest font", "2", keep_font, NULL);
    CHECK(fd != NULL);
    pump(300);
    CHECK(wm_sync() == 0 && list());
    o = window_titled("uitest owner");
    w = window_titled("uitest font");
    CHECK(o != NULL && w != NULL);
    if (o != NULL && w != NULL) {
        CHECK(w->modal && w->owner_window == o->id && w->focused);
        CHECK(w->r.w <= 640 && w->r.h <= 200);
        // The dialog is wide: clamped to the screen rather than centered when the owner is off-center.
        CHECK(w->r.x >= 0 && w->r.y >= 0 && w->r.x + w->r.w <= 640 && w->r.y + w->r.h <= 480);
    }
    ui_timer(100, false, end_with_ok, fd);
    CHECK(ui_dialog_run(fd) == UI_ID_OK && strcmp(box_font, "2") == 0);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 1);

    // The text theme dialog (18.7.1c): shown modal, owned, focused and on the screen; it ends
    // with ECANCELED when its owner goes (nothing is stored: only OK writes the setting).
    ui_timer(500, false, probe_theme_dialog, owner);
    errno = 0;
    CHECK(ui_theme_dialog_run(owner, "uitest", "light", NULL) == -1 && errno == ECANCELED);
    CHECK(theme_dialog_ok);
    owner = ui_window_new("uitest owner", 300, 200, 0);
    CHECK(owner != NULL);
    pump(200);

    // The file dialog (9.2.21), on the volumes' listing: modal, owned, focused, on the screen.
    ui_window *fl = ui_file_dialog(owner, UI_FILE_OPEN, "uitest file", "/", "All|*", NULL, NULL);
    CHECK(fl != NULL);
    pump(300);
    CHECK(wm_sync() == 0 && list());
    o = window_titled("uitest owner");
    w = window_titled("uitest file");
    CHECK(o != NULL && w != NULL);
    if (o != NULL && w != NULL) {
        CHECK(w->modal && w->owner_window == o->id && w->focused);
        CHECK(w->r.w <= 640 && w->r.h <= 480);
        // Not centered when that would push it off the screen (it is 310 px tall).
        CHECK(w->r.x >= 0 && w->r.y >= 0 && w->r.x + w->r.w <= 640 && w->r.y + w->r.h <= 480);
    }
    CHECK(ui_file_dialog_path(fl) == NULL);
    ui_timer(100, false, end_with_cancel, fl);
    CHECK(ui_dialog_run(fl) == UI_ID_CANCEL);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 1);

    // Folder mode (9.5c) on "/": opens and cancels (the rows are checked by the host test).
    ui_window *fo = ui_file_dialog(owner, UI_FILE_FOLDER, NULL, "/", NULL, NULL, NULL);
    CHECK(fo != NULL);
    pump(300);
    CHECK(wm_sync() == 0 && list() && window_titled("Select Folder") != NULL);
    ui_timer(100, false, end_with_cancel, fo);
    CHECK(ui_dialog_run(fo) == UI_ID_CANCEL);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 1);
    ui_widget_destroy(owner);
    pump(100);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 0);
}

static void destroy_win(int id, void *user)
{
    (void)id;
    ui_widget_destroy(user);
}

static void test_run_ends(void)
{
    ui_window *win = ui_window_new("uitest run", 100, 50, 0);
    CHECK(win != NULL);
    ui_timer(200, false, destroy_win, win);
    long start = now_ms();
    CHECK(ui_run() == 0 && now_ms() - start < 2000);
    CHECK(wm_sync() == 0 && list() && windows_of(getpid()) == 0);
}

// A killed program leaves no window behind.
static void test_killed(void)
{
    char *argv[] = { "uitest", "hold", NULL };
    int pid = spawn("/sd/tests/uitest", argv, -1);
    CHECK(pid > 0);
    bool up = false;
    for (long end = now_ms() + 3000; !up && now_ms() < end; sleep_ms(50))
        up = list() && windows_of(pid) == 1;
    CHECK(up);
    CHECK(kill(pid, SIGKILL) == 0 && wait_code(pid) == 128 + SIGKILL);
    bool gone = false;
    for (long end = now_ms() + 2000; !gone && now_ms() < end; sleep_ms(50))
        gone = list() && client_of(pid) == NULL && windows_of(pid) == 0;
    CHECK(gone);
}

int main(int argc, char **argv)
{
    if (argc >= 2) {
        if (strcmp(argv[1], "hold") == 0)
            return child_hold();
        if (strcmp(argv[1], "clip") == 0)
            return child_clip();
        if (strcmp(argv[1], "drag") == 0)
            return child_drag();
        if (strcmp(argv[1], "loadbench") == 0)
            return child_loadbench();
        if (strcmp(argv[1], "areabench") == 0)
            return child_areabench();
        fprintf(stderr, "usage: uitest [hold | clip | drag | areabench | loadbench]\n");
        return 2;
    }
    if (exists("/mq/wm")) {
        fprintf(stderr, "uitest: a window manager is running already; stop it first\n");
        return 1;
    }
    test_start();
    test_windows();
    test_widgets();
    test_toggles();
    test_fields();
    test_scrolls();
    test_lists();
    test_tree();
    test_dropdown();
    test_group_image_progress();
    test_slider();
    test_areas();
    test_hex();
    test_code();
    test_tabs();
    test_split();
    test_md();
    test_html();
    test_popup_menu();
    test_theme();
    test_dialogs();
    test_boxes();
    test_loop();
    test_run_ends();
    test_killed();
    CHECK(!file_has(LOG, "out of sync"));   // no card errors all along
    ui_exit();
    if (wm_pid > 0) {
        kill(wm_pid, SIGTERM);
        wait_code(wm_pid);
    }
    if (failed == 0)
        unlink(LOG);   // kept when something failed
    printf("uitest: %d passed, %d failed\n", passed, failed);
    return failed > 0;
}
