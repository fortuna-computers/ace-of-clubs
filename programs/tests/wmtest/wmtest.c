// wmtest: checks the window manager and its client library (tasks 9.0.3,
// 9.1.1, 9.1.3).
// Needs the graphics card, and no WM running: it starts /sys/wm/wm itself,
// with its log in wmtest.log (sh has no 2>), and kills it at the end.
// Prints one line per failed check and a summary.
// wmtest child: draws 200 batches into its own window, then syncs.
// wmtest hold FONTS: 2 windows, an image slot and FONTS font slots; waits.
// wmtest half: a raw client that sends the first message of a batch, exits.
// wmtest hang: a raw client that sends 100 SYNCs and never reads; the WM ends it
//   (SIGTERM) after it drops it as hung.
// wmtest wait: waits for events; exits 0 when the WM goes (ECONNRESET).
// wmtest old: a raw client of protocol version 1; exits 0 if the WM answers
//   with its own version (the library then fails with EPROTO).
// wmtest full: takes the card full screen (task 9.17d), opens its events
//   and waits to be killed.
#include <ace/config.h>
#include <ace/gpu.h>
#include <errno.h>
#include <fcntl.h>
#include <fortuna_client.h>
#include <mqueue.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

WM_GUI_PROGRAM();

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

#define LOG "wmtest.log"
#define LOG2 "wmtest2.log"
#define LIST_OUT "wmlist.txt"
#define BATCHES 200
#define BAR_H 18           // the menu bar with the default theme (font 0: 14 + 4)
// A normal window's frame with the default theme: edge 1, title bar 18 and
// its line; shadow 2.
#define FRAME_TOP 20
#define FRAME_LEFT 1
#define FRAME_RIGHT 3
#define FRAME_BOTTOM 3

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

// Start path with argv; stdout and stderr into out when it's >= 0.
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

static int spawn_self(const char *mode, const char *arg)
{
    char *argv[] = { "wmtest", (char *)mode, (char *)arg, NULL };
    return spawn("/sd/tests/wmtest", argv, -1);
}

static int wait_code(int pid)
{
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return -1;
    return WEXITSTATUS(status);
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

// How many times text is in the file.
static int file_count(const char *path, const char *text)
{
    int n = 0;
    static char buf[16384];
    int fd = open(path, O_RDONLY);
    ssize_t len = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0)
        close(fd);
    buf[len > 0 ? len : 0] = '\0';
    for (const char *p = buf; (p = strstr(p, text)) != NULL; p += strlen(text))
        n++;
    return n;
}

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

// The next event of type for win (0: any window), within ms; others skipped.
static bool event_for(wm_event_type type, int win, int ms, wm_event *ev)
{
    long end = now_ms() + ms;
    for (;;) {
        int left = (int)(end - now_ms());
        if (left < 0 || wm_event_next(ev, left) != 1)
            return false;
        if (ev->type == type && (win == 0 || ev->window == win))
            return true;
    }
}

static bool card_expose_for(int win, int ms)
{
    wm_event ev;
    long end = now_ms() + ms;
    while (event_for(WM_EV_CARD, win, (int)(end - now_ms()), &ev)) {
        if (ev.card.type == FC_EV_EXPOSE)
            return true;
    }
    return false;
}

static int window(const char *title, int x, int y, int w, int h, bool popup)
{
    wm_window_spec s = { .x = x, .y = y, .w = w, .h = h, .background = 0, .popup = popup,
                         .title = title };
    return wm_window_create(&s);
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

static wm_window_info *window_of(int pid)
{
    for (int i = 0; i < nwindows && i < 64; i++) {
        if (windows[i].owner == pid)
            return &windows[i];
    }
    return NULL;
}

// Wait until pid is a client of the WM (with windows windows at least).
static bool wait_client(int pid, int windows_at_least)
{
    for (long end = now_ms() + 3000; now_ms() < end; sleep_ms(50)) {
        if (!list())
            return false;
        wm_client_info *c = client_of(pid);
        if (c != NULL && c->windows >= windows_at_least)
            return true;
    }
    return false;
}

static bool wait_client_gone(int pid)
{
    for (long end = now_ms() + 2000; now_ms() < end; sleep_ms(50)) {
        if (list() && client_of(pid) == NULL && window_of(pid) == NULL)
            return true;
    }
    return false;
}

// A little drawing for a window: whole commands.
static size_t drawing(uint8_t *b, size_t max, int i)
{
    size_t n = 0;
    n += (size_t)fc_clear(b + n, max - n, (uint8_t)(i % 16));
    n += (size_t)fc_line(b + n, max - n, 0, 0, (int16_t)(i % 100), 50, 15);
    n += (size_t)fc_text(b + n, max - n, 4, 4, FC_FONT_FORTUNA, 15, FC_TRANSPARENT, "wmtest", 6);
    return n;
}

// ---- Raw clients (the protocol by hand, to misbehave) ----------------------

typedef struct {
    mqd_t out, in;
} raw_t;

static int raw_connect_version(raw_t *r, uint8_t version, uint8_t *welcome_version)
{
    char out_name[32], in_name[32];
    snprintf(out_name, sizeof out_name, WM_QUEUE_OUT, getpid());
    snprintf(in_name, sizeof in_name, WM_QUEUE_IN, getpid());
    struct mq_attr oa = { .mq_maxmsg = WM_OUT_MAXMSG, .mq_msgsize = WM_OUT_MSGSIZE };
    struct mq_attr ia = { .mq_maxmsg = WM_IN_MAXMSG, .mq_msgsize = WM_IN_MSGSIZE };
    r->out = mq_open(out_name, O_CREAT | O_EXCL | O_WRONLY, 0600, &oa);
    r->in = mq_open(in_name, O_CREAT | O_EXCL | O_RDONLY, 0600, &ia);
    mqd_t hello = mq_open(WM_QUEUE, O_WRONLY);
    if (r->out < 0 || r->in < 0 || hello < 0)
        return -1;
    wm_msg m = { .type = WM_HELLO, .hello = { version, (uint32_t)getpid() } };
    uint8_t buf[WM_IN_MSGSIZE];
    int n = wm_pack(&m, buf, sizeof buf);
    mq_send(hello, (const char *)buf, (size_t)n, 0);
    mq_close(hello);
    ssize_t got = mq_receive(r->in, (char *)buf, sizeof buf, NULL);   // WELCOME
    mq_unlink(out_name);
    mq_unlink(in_name);
    if (welcome_version != NULL)
        *welcome_version = got > 1 ? buf[1] : 0;
    return got > 0 && buf[0] == WM_WELCOME ? 0 : -1;
}

static int raw_connect(raw_t *r)
{
    return raw_connect_version(r, WM_PROTO_VERSION, NULL);
}

static int raw_send(raw_t *r, const wm_msg *m)
{
    static uint8_t buf[WM_OUT_MSGSIZE];
    int n = wm_pack(m, buf, sizeof buf);
    return n < 0 ? -1 : mq_send(r->out, (const char *)buf, (size_t)n, 0);
}

// WINDOW_CREATE by hand; the window id, from the REPLY.
static int raw_window(raw_t *r)
{
    wm_msg m = { .type = WM_WINDOW_CREATE, .req = 1,
                 .create = { .r = { WM_PLACE_AUTO, WM_PLACE_AUTO, 100, 50 }, .background = 0 } };
    if (raw_send(r, &m) < 0)
        return -1;
    uint8_t buf[WM_IN_MSGSIZE];
    for (;;) {
        ssize_t n = mq_receive(r->in, (char *)buf, sizeof buf, NULL);
        wm_msg rep;
        if (n < 0)
            return -1;
        if (wm_unpack(buf, (size_t)n, &rep) == 0 && rep.type == WM_REPLY && rep.req == 1)
            return rep.reply.status == 0 ? rep.reply.value : -1;
    }
}

static int child_half(void)
{
    raw_t r;
    int win;
    if (raw_connect(&r) < 0 || (win = raw_window(&r)) < 0)
        return 1;
    static uint8_t data[1000];
    wm_msg m = { .type = WM_DRAW, .id = (uint16_t)win,
                 .chunk = { .flags = WM_CHUNK_MORE, .total = 20000, .data = data, .len = sizeof data } };
    return raw_send(&r, &m) < 0 ? 2 : 0;   // and exits mid-batch
}

static int child_old(void)
{
    raw_t r;
    uint8_t version = 0;
    if (raw_connect_version(&r, 1, &version) < 0)
        return 1;
    return version == WM_PROTO_VERSION ? 0 : 2;
}

static int child_hang(void)
{
    raw_t r;
    if (raw_connect(&r) < 0)
        return 1;
    for (int i = 0; i < 100; i++) {
        wm_msg m = { .type = WM_SYNC, .req = (uint16_t)(i + 10) };
        if (raw_send(&r, &m) < 0)
            return 2;
    }
    // Never reads and never exits: the WM must end it (SIGTERM, task 18.5.3).
    sleep(10);
    return 3;
}

// ---- Library children ---------------------------------------------------

static int child_draw(void)
{
    if (wm_connect() < 0)
        return 1;
    int win = window("child", WM_PLACE_AUTO, WM_PLACE_AUTO, 160, 80, false);
    if (win < 0)
        return 2;
    uint8_t b[256];
    for (int i = 0; i < BATCHES; i++) {
        if (wm_draw(win, b, drawing(b, sizeof b, i)) < 0)
            return 3;
    }
    return wm_sync() == 0 ? 0 : 4;
}

static int child_hold(int fonts)
{
    if (wm_connect() < 0)
        return 1;
    if (window("hold", WM_PLACE_AUTO, WM_PLACE_AUTO, 80, 40, false) < 0
        || window("hold", WM_PLACE_AUTO, WM_PLACE_AUTO, 80, 40, false) < 0
        || wm_image_alloc() < 0)
        return 2;
    for (int i = 0; i < fonts; i++) {
        if (wm_font_alloc() < 0)
            return 3;
    }
    wm_event ev;
    while (wm_event_next(&ev, -1) == 1) {
    }
    return 4;
}

static int child_wait(void)
{
    if (wm_connect() < 0)
        return 1;
    wm_event ev;
    while (wm_event_next(&ev, -1) == 1) {
    }
    return errno == ECONNRESET ? 0 : 2;
}

// A window, focused, then the card full screen with its events fd open;
// waits to be killed. Codes: where it stopped.
static int child_full(void)
{
    if (wm_connect() < 0)
        return 1;
    int win = window("full", WM_PLACE_AUTO, WM_PLACE_AUTO, 120, 60, false);
    if (win < 0)
        return 2;
    wm_event ev;
    if (!event_for(WM_EV_FOCUS, win, 2000, &ev))
        return 3;
    if (wm_fullscreen(win, true) < 0)
        return 4;
    if (ace_gpu_open(ACE_GPU_EVENTS) < 0)
        return 5;
    for (;;)
        sleep_ms(1000);
}

// ---- Checks ---------------------------------------------------------------

static void test_start(void)
{
    errno = 0;
    CHECK(wm_connect() == -1 && errno == ENOENT);   // no WM yet

    int log = open(LOG, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    CHECK(log >= 0);
    char *argv[] = { "wm", NULL };
    wm_pid = spawn("/sys/wm/wm", argv, log);
    close(log);
    CHECK(wm_pid > 0);
    // /wm exists before the card is ready; "running" comes once it serves.
    long end = now_ms() + 5000;
    while (!file_has(LOG, "wm: running") && now_ms() < end)
        sleep_ms(50);
    CHECK(exists("/mq/wm") && file_has(LOG, "wm: running"));

    // A second WM refuses to start.
    int log2 = open(LOG2, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int pid = spawn("/sys/wm/wm", argv, log2);
    close(log2);
    CHECK(pid > 0 && wait_code(pid) == 1);
    CHECK(file_has(LOG2, "another window manager is running"));
    unlink(LOG2);
}

static void test_connect(void)
{
    CHECK(wm_connect() == 0);
    const wm_info *s = wm_screen();
    CHECK(s != NULL && s->width > 0 && s->height > 0 && s->max_windows > 1);
    errno = 0;
    CHECK(wm_connect() == -1 && errno == EISCONN);
    CHECK(wm_fd() >= 0);
}

static void test_window(void)
{
    int win = window("first", WM_PLACE_AUTO, WM_PLACE_AUTO, 200, 100, false);
    CHECK(win > 0);
    wm_event ev;
    CHECK(event_for(WM_EV_GEOMETRY, win, 2000, &ev) && ev.geometry.w == 200
          && ev.geometry.h == 100);
    CHECK(card_expose_for(win, 2000));
    CHECK(wm_window_destroy(win) == 0);
    CHECK(wm_sync() == 0 && list() && window_of(getpid()) == NULL);

    errno = 0;
    CHECK(window("bad", 0, 0, 10, 0, false) == -1 && errno == EINVAL);
}

static void test_draw(void)
{
    int win = window("draw", WM_PLACE_AUTO, WM_PLACE_AUTO, 300, 200, false);
    CHECK(win > 0);
    uint8_t b[256];
    int ok = 0;
    for (int i = 0; i < BATCHES; i++)
        ok += wm_draw(win, b, drawing(b, sizeof b, i)) == 0;
    CHECK(ok == BATCHES);
    CHECK(wm_sync() == 0);

    // 150 KB of raw pixels: one batch, split by the library.
    enum { W = 640, H = 480 };
    size_t pixels = (W + 1) / 2 * H;
    uint8_t *src = malloc(pixels), *cmd = malloc(pixels + 16);
    CHECK(src != NULL && cmd != NULL);
    if (src != NULL && cmd != NULL) {
        for (size_t i = 0; i < pixels; i++)
            src[i] = (uint8_t)(i * 7);
        int n = fc_raw_pixels(cmd, pixels + 16, 0, 0, W, H, src);
        CHECK(n > 150000 && wm_draw(win, cmd, (size_t)n) == 0);
        CHECK(wm_sync() == 0);
    }
    free(src);
    free(cmd);

    static uint8_t over[WM_BATCH_MAX + 1];
    errno = 0;
    CHECK(wm_draw(win, over, sizeof over) == -1 && errno == EMSGSIZE);
    CHECK(wm_window_destroy(win) == 0);
}

static void test_two_children(void)
{
    int a = spawn_self("child", NULL), b = spawn_self("child", NULL);
    CHECK(a > 0 && b > 0);
    CHECK(wait_code(a) == 0);
    CHECK(wait_code(b) == 0);
}

// The next ERROR event, within ms.
static bool error_event(int err, uint8_t type, int id, int ms)
{
    wm_event ev;
    return event_for(WM_EV_ERROR, 0, ms, &ev) && ev.error.err == err && ev.error.msg_type == type
           && ev.error.id == id;
}

static void test_ownership_and_death(void)
{
    int pid = spawn_self("hold", "0");
    CHECK(pid > 0 && wait_client(pid, 2));
    wm_client_info *c = client_of(pid);
    CHECK(c != NULL && c->windows == 2 && c->images == 1);
    wm_window_info *w = window_of(pid);
    CHECK(w != NULL && strcmp(w->title, "hold") == 0);
    if (w != NULL) {
        uint8_t b[64];
        CHECK(wm_draw(w->id, b, drawing(b, sizeof b, 1)) == 0);   // refused by the WM
        CHECK(wm_sync() == 0);                                     // still works
        CHECK(error_event(EPERM, WM_DRAW, w->id, 1000));
        wm_menu_item items[] = { { 0, 0, 0, 0, 0, "File" }, { 1, 0, 1, 0, 0, "Quit" } };
        CHECK(wm_menu_set(w->id, items, 2) == 0 && error_event(EPERM, WM_MENU_SET, w->id, 1000));
        CHECK(wm_menu_popup(w->id, 5, 5, items + 1, 1) == 0
              && error_event(EPERM, WM_MENU_POPUP, w->id, 1000));
    }
    CHECK(wm_image_free(0) == 0 && error_event(EPERM, WM_IMAGE_FREE, 0, 1000));
    static const uint8_t fvb[9 + 2] = { 'F', 'B', 1, 2, 0, 1, 0, 255, 0, 0x12 };
    errno = 0;
    CHECK(wm_upload(0, fvb, sizeof fvb) == -1 && errno == EPERM);

    // Killed: its windows and slot go (and the log says so).
    CHECK(kill(pid, SIGTERM) == 0);
    wait_code(pid);
    CHECK(wait_client_gone(pid));
    char line[48];
    snprintf(line, sizeof line, "client %d gone", pid);
    CHECK(file_has(LOG, line));
}

static void test_slots(void)
{
    int pid = spawn_self("hold", "8");
    CHECK(pid > 0 && wait_client(pid, 2));
    for (long end = now_ms() + 2000; now_ms() < end; sleep_ms(50)) {
        wm_client_info *c = list() ? client_of(pid) : NULL;
        if (c != NULL && c->fonts == 8)
            break;
    }
    errno = 0;
    CHECK(wm_font_alloc() == -1 && errno == ENOSPC);
    CHECK(kill(pid, SIGTERM) == 0);
    wait_code(pid);
    int slot = -1;
    for (long end = now_ms() + 2000; slot < 0 && now_ms() < end; sleep_ms(50))
        slot = wm_font_alloc();
    CHECK(slot >= 8 && slot <= 15);   // cleanup freed them
    CHECK(wm_font_free(slot) == 0);
}

static void test_upload(void)
{
    int slot = wm_image_alloc();
    CHECK(slot >= 0 && slot < 1024);
    // A 16x16 image, uncompressed (FVB format 0).
    static uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 255, 0 };
    for (int i = 9; i < (int)sizeof fvb; i++)
        fvb[i] = (uint8_t)(i * 17);
    CHECK(wm_upload(slot, fvb, sizeof fvb) == 0);
    CHECK(wm_upload(slot, fvb, sizeof fvb) == 0);   // again: replaces it
    int win = window("image", WM_PLACE_AUTO, WM_PLACE_AUTO, 64, 64, false);
    uint8_t b[32];
    int n = fc_image(b, sizeof b, 8, 8, (uint16_t)slot);
    CHECK(win > 0 && wm_draw(win, b, (size_t)n) == 0 && wm_sync() == 0);
    static const uint8_t bad[] = { 'X', 'Y', 1, 2, 3 };
    errno = 0;
    CHECK(wm_upload(slot, bad, sizeof bad) == -1 && errno == EINVAL);
    CHECK(wm_image_free(slot) == 0);
    errno = 0;
    CHECK(wm_upload(slot, fvb, sizeof fvb) == -1 && errno == EINVAL);   // freed
    CHECK(wm_window_destroy(win) == 0);
}

static void test_half(void)
{
    int pid = spawn_self("half", NULL);
    CHECK(pid > 0 && wait_code(pid) == 0);
    CHECK(wait_client_gone(pid));
    CHECK(wm_sync() == 0);
    char line[64];
    snprintf(line, sizeof line, "client %d: its unfinished batch discarded", pid);
    CHECK(file_has(LOG, line));
}

static void test_list(void)
{
    int win = window("abc", 50, 60, 120, 80, false);
    CHECK(win > 0 && wm_sync() == 0 && list());
    wm_window_info *w = window_of(getpid());
    CHECK(w != NULL && w->id == win && strcmp(w->title, "abc") == 0);
    CHECK(w != NULL && w->r.x == 50 && w->r.y == 60 && w->r.w == 120 && w->r.h == 80);
    CHECK(w != NULL && !w->popup && w->focused);
    wm_client_info *c = client_of(getpid());
    CHECK(c != NULL && c->self && c->windows == 1);

    int out = open(LIST_OUT, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    char *argv[] = { "wm", "list", NULL };
    int pid = spawn("/sys/wm/wm", argv, out);
    close(out);
    CHECK(pid > 0 && wait_code(pid) == 0);
    char line[96];
    snprintf(line, sizeof line, "window %d: client %d, 50,60 120x80, focused \"abc\"", win, getpid());
    CHECK(file_has(LIST_OUT, line));
    snprintf(line, sizeof line, "client %d: 1 windows", getpid());
    CHECK(file_has(LIST_OUT, line));
    unlink(LIST_OUT);

    // Popups: no frame (the geometry is the client part's), never focused.
    int pop = window(NULL, 10, 20, 50, 30, true);
    wm_event ev;
    CHECK(pop > 0 && event_for(WM_EV_GEOMETRY, pop, 1000, &ev));
    CHECK(ev.geometry.x == 10 && ev.geometry.y == 20 && ev.geometry.w == 50 && ev.geometry.h == 30);
    CHECK(wm_sync() == 0 && list());
    bool listed = false;
    for (int i = 0; i < nwindows && i < 64; i++) {
        if (windows[i].id == pop)
            listed = windows[i].popup && !windows[i].focused;
        if (windows[i].id == win)
            CHECK(windows[i].focused);   // keys still go to the normal window
    }
    CHECK(listed);
    CHECK(wm_window_destroy(pop) == 0);
    CHECK(wm_window_destroy(win) == 0);
}

// The window's line in `wm list`'s output holds text.
static bool listed_with(int win, const char *text)
{
    int out = open(LIST_OUT, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    char *argv[] = { "wm", "list", NULL };
    int pid = spawn("/sys/wm/wm", argv, out);
    close(out);
    if (pid < 0 || wait_code(pid) != 0)
        return false;
    static char buf[4096];
    int fd = open(LIST_OUT, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0)
        close(fd);
    unlink(LIST_OUT);
    buf[n > 0 ? n : 0] = '\0';
    char start[24];
    snprintf(start, sizeof start, "window %d:", win);
    const char *line = strstr(buf, start);
    if (line == NULL)
        return false;
    const char *end = strchr(line, '\n');
    const char *hit = strstr(line, text);
    return hit != NULL && (end == NULL || hit < end);
}

static bool has_menus(int win)
{
    if (!list())
        return false;
    for (int i = 0; i < nwindows && i < 64; i++) {
        if (windows[i].id == win)
            return windows[i].menus;
    }
    return false;
}

// A MENU_SET that must be refused with EINVAL, the WM's log naming rule.
static void menu_refused(int win, const wm_menu_item *items, size_t n, const char *rule)
{
    CHECK(wm_menu_set((uint16_t)win, items, n) == 0);
    CHECK(error_event(EINVAL, WM_MENU_SET, win, 1000));
    char line[96];
    snprintf(line, sizeof line, "MENU_SET window %d %s", win, rule);
    CHECK(wm_sync() == 0 && file_has(LOG, line));
}

static void test_menus(void)
{
    int win = window("menus", WM_PLACE_AUTO, WM_PLACE_AUTO, 200, 100, false);
    CHECK(win > 0);
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, 1, WM_MOD_CTRL, 'n', "New" },
        { 1, 0, 0, 0, 0, "Open Recent" },
        { 2, 0, 2, 0, 0, "a.txt" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, WM_MENU_DISABLED, 3, WM_MOD_CTRL | WM_MOD_SHIFT, 's', "Save As…" },
        { 1, WM_MENU_CHECKED, 4, 0, WM_KEY_HID(0x3E), "Auto-save" },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, 5, 0, 0, "About" },
    };
    CHECK(wm_menu_set((uint16_t)win, items, sizeof items / sizeof items[0]) == 0);
    CHECK(wm_sync() == 0 && has_menus(win));
    CHECK(listed_with(win, ", menus"));
    CHECK(wm_menu_set((uint16_t)win, NULL, 0) == 0);   // count 0 removes them
    CHECK(wm_sync() == 0 && !has_menus(win));
    CHECK(!listed_with(win, ", menus"));

    // Refused: the menus stay as they were.
    CHECK(wm_menu_set((uint16_t)win, items, sizeof items / sizeof items[0]) == 0);
    const wm_menu_item jump[] = { { 0, 0, 0, 0, 0, "File" }, { 2, 0, 1, 0, 0, "New" } };
    menu_refused(win, jump, 2, "item 1: depth jumps 0 -> 2");
    const wm_menu_item twice[] = { { 0, 0, 0, 0, 0, "File" }, { 1, 0, 1, WM_MOD_CTRL, 's', "a" },
                                   { 1, 0, 2, WM_MOD_CTRL, 'S', "b" } };
    menu_refused(win, twice, 3, "item 2: shortcut Ctrl+S already on item 1");
    const wm_menu_item f10[] = { { 0, 0, 0, 0, 0, "File" },
                                 { 1, 0, 1, 0, WM_KEY_HID(0x43), "a" } };
    menu_refused(win, f10, 2, "item 1: F10 is the window manager's key");
    CHECK(has_menus(win));

    int pop = window(NULL, 10, 100, 50, 30, true);
    CHECK(pop > 0);
    menu_refused(pop, items, 2, "a popup has no menus");
    CHECK(wm_window_destroy(pop) == 0);

    // Too big for one message.
    static wm_menu_item many[300];
    many[0] = (wm_menu_item){ 0, 0, 0, 0, 0, "File" };
    for (int i = 1; i < 300; i++)
        many[i] = (wm_menu_item){ 1, 0, (uint16_t)i, 0, 0, "An item with a long label, 36 b." };
    errno = 0;
    CHECK(wm_menu_set((uint16_t)win, many, 300) == -1 && errno == EMSGSIZE);
    CHECK(wm_window_destroy(win) == 0);
}

// A MENU_POPUP that must be refused with EINVAL, the WM's log naming rule.
static void popup_refused(int win, const wm_menu_item *items, size_t n, const char *rule)
{
    CHECK(wm_menu_popup((uint16_t)win, 5, 5, items, n) == 0);
    CHECK(error_event(EINVAL, WM_MENU_POPUP, win, 1000));
    char line[96];
    snprintf(line, sizeof line, "MENU_POPUP window %d %s", win, rule);
    CHECK(wm_sync() == 0 && file_has(LOG, line));
}

// Popup menus (task 9.2.9): opened, replaced, refused, gone with the window.
static void test_popup_menus(void)
{
    int win = window("popup menus", WM_PLACE_AUTO, WM_PLACE_AUTO, 200, 100, false);
    CHECK(win > 0);
    const wm_menu_item items[] = {
        { 0, 0, 1, WM_MOD_CTRL, 'x', "Cut" },
        { 0, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 0, WM_MENU_DISABLED, 2, 0, 0, "Paste" },
        { 0, 0, 0, 0, 0, "More" },
        { 1, 0, 3, WM_MOD_SHIFT, WM_KEY_HID(0x43), "Shift+F10 shown" },
    };
    size_t n = sizeof items / sizeof items[0];
    wm_event ev;
    CHECK(wm_menu_popup((uint16_t)win, 10, 10, items, n) == 0 && wm_sync() == 0);
    CHECK(!event_for(WM_EV_ERROR, 0, 200, &ev));
    // A second one closes the first: its DONE, not picked.
    CHECK(wm_menu_popup((uint16_t)win, 150, 80, items, n) == 0);
    CHECK(event_for(WM_EV_MENU_POPUP_DONE, win, 1000, &ev) && ev.popup_done.window == win
          && !ev.popup_done.picked);
    // Refusals leave it open.
    popup_refused(win, items, 0, "no items");
    const wm_menu_item deep[] = { { 0, 0, 1, 0, 0, "a" }, { 1, 0, 2, 0, 0, "b" },
                                  { 2, 0, 3, 0, 0, "c" } };
    popup_refused(win, deep, 3, "item 2: depth 2 over 1");
    const wm_menu_item lines[] = { { 0, WM_MENU_SEPARATOR, 0, 0, 0, "" },
                                   { 0, WM_MENU_DISABLED, 1, 0, 0, "grey" } };
    popup_refused(win, lines, 2, "no item can be picked");
    const wm_menu_item f10[] = { { 0, 0, 1, 0, WM_KEY_HID(0x43), "a" } };
    popup_refused(win, f10, 1, "item 0: F10 is the window manager's key");
    CHECK(wm_menu_popup(9999, 5, 5, items, n) == 0 && error_event(EINVAL, WM_MENU_POPUP, 9999, 1000));
    int pop = window(NULL, 10, 100, 50, 30, true);   // a popup may have one
    CHECK(pop > 0 && wm_menu_popup((uint16_t)pop, 0, 0, items, n) == 0);
    CHECK(event_for(WM_EV_MENU_POPUP_DONE, win, 1000, &ev) && !ev.popup_done.picked);
    CHECK(wm_window_destroy(pop) == 0 && wm_sync() == 0);   // gone with it: no DONE
    CHECK(!event_for(WM_EV_MENU_POPUP_DONE, 0, 200, &ev));
    // Minimized: closed (DONE), and refused.
    CHECK(wm_menu_popup((uint16_t)win, 10, 10, items, n) == 0);
    CHECK(wm_window_state((uint16_t)win, WM_STATE_MINIMIZED) == 0);
    CHECK(event_for(WM_EV_MENU_POPUP_DONE, win, 1000, &ev) && !ev.popup_done.picked);
    popup_refused(win, items, n, "minimized");
    // Too big for one message.
    static wm_menu_item many[300];
    for (int i = 0; i < 300; i++)
        many[i] = (wm_menu_item){ 0, 0, (uint16_t)i, 0, 0, "An item with a long label, 36 b." };
    errno = 0;
    CHECK(wm_menu_popup((uint16_t)win, 0, 0, many, 300) == -1 && errno == EMSGSIZE);
    CHECK(wm_window_destroy(win) == 0 && wm_sync() == 0);
}

// No window goes into the bar's strip.
static void test_bar_strip(void)
{
    wm_event ev;
    int win = window("strip", 50, 5, 100, 50, false);
    CHECK(win > 0 && event_for(WM_EV_GEOMETRY, win, 1000, &ev));
    CHECK(ev.geometry.x == 50 && ev.geometry.y >= BAR_H + 2 && ev.geometry.w == 100);
    int top = ev.geometry.y;   // the client part's top with the frame's top at the bar
    CHECK(wm_window_configure(win, 60, 200, 100, 50) == 0);
    CHECK(event_for(WM_EV_GEOMETRY, win, 1000, &ev) && ev.geometry.y == 200);
    CHECK(wm_window_configure(win, 60, 0, 100, 50) == 0);
    CHECK(event_for(WM_EV_GEOMETRY, win, 1000, &ev) && ev.geometry.y == top);
    CHECK(ev.geometry.x == 60 && ev.geometry.h == 50);
    CHECK(wm_window_destroy(win) == 0);

    int pop = window(NULL, 10, 3, 50, 30, true);   // popups too
    CHECK(pop > 0 && event_for(WM_EV_GEOMETRY, pop, 1000, &ev) && ev.geometry.y == BAR_H);
    CHECK(wm_window_configure(pop, 10, -40, 50, 30) == 0);
    CHECK(wm_sync() == 0 && list());
    for (int i = 0; i < nwindows && i < 64; i++) {
        if (windows[i].id == pop)
            CHECK(windows[i].r.y == BAR_H);
    }
    CHECK(wm_window_destroy(pop) == 0);
}

// The next GEOMETRY or STATE event for win, within ms (others skipped).
static bool geometry_or_state(int win, int ms, wm_event *ev)
{
    long end = now_ms() + ms;
    for (;;) {
        int left = (int)(end - now_ms());
        if (left < 0 || wm_event_next(ev, left) != 1)
            return false;
        if ((ev->type == WM_EV_GEOMETRY || ev->type == WM_EV_STATE) && ev->window == win)
            return true;
    }
}

static bool state_event(int win, uint8_t state, int ms)
{
    wm_event ev;
    return geometry_or_state(win, ms, &ev) && ev.type == WM_EV_STATE && ev.state.window == win
           && ev.state.state == state;
}

static wm_window_info *listed(int win)
{
    for (int i = 0; i < nwindows && i < 64; i++) {
        if (windows[i].id == win)
            return &windows[i];
    }
    return NULL;
}

// Minimize, maximize, restore (task 9.1.3), by requests instead of the mouse.
static void test_states(void)
{
    const wm_info *s = wm_screen();
    wm_event ev;
    int a = window("states", 50, 100, 200, 100, false);
    CHECK(a > 0 && event_for(WM_EV_GEOMETRY, a, 1000, &ev));

    // Maximized (task 9.20): the whole work area, no frame, then STATE.
    CHECK(wm_window_state((uint16_t)a, WM_STATE_MAXIMIZED) == 0);
    CHECK(geometry_or_state(a, 1000, &ev) && ev.type == WM_EV_GEOMETRY);
    CHECK(ev.geometry.x == 0 && ev.geometry.y == BAR_H);
    CHECK(s != NULL && ev.geometry.w == s->width && ev.geometry.h == s->height - BAR_H);
    CHECK(state_event(a, WM_STATE_MAXIMIZED, 1000));
    CHECK(listed_with(a, ", maximized"));
    // Minimized and maximized again: still frameless, the same place.
    CHECK(wm_window_state((uint16_t)a, WM_STATE_MINIMIZED) == 0);
    CHECK(state_event(a, WM_STATE_MINIMIZED, 1000));
    CHECK(wm_window_state((uint16_t)a, WM_STATE_MAXIMIZED) == 0);
    CHECK(state_event(a, WM_STATE_MAXIMIZED, 1000));
    CHECK(wm_sync() == 0 && list() && listed(a) != NULL && listed(a)->r.x == 0
          && listed(a)->r.y == BAR_H);
    // Restored: the old rectangle back.
    CHECK(wm_window_state((uint16_t)a, WM_STATE_NORMAL) == 0);
    CHECK(geometry_or_state(a, 1000, &ev) && ev.type == WM_EV_GEOMETRY);
    CHECK(ev.geometry.x == 50 && ev.geometry.y == 100 && ev.geometry.w == 200
          && ev.geometry.h == 100);
    CHECK(state_event(a, WM_STATE_NORMAL, 1000));
    CHECK(!listed_with(a, ", maximized"));

    // Minimized: STATE, no GEOMETRY; not focused; drawing accepted.
    CHECK(wm_window_state((uint16_t)a, WM_STATE_MINIMIZED) == 0);
    CHECK(state_event(a, WM_STATE_MINIMIZED, 1000));
    CHECK(listed_with(a, ", minimized"));
    CHECK(wm_sync() == 0 && list() && listed(a) != NULL && listed(a)->minimized
          && !listed(a)->focused);
    uint8_t b[64];
    CHECK(wm_draw(a, b, drawing(b, sizeof b, 1)) == 0 && wm_sync() == 0);
    CHECK(!event_for(WM_EV_ERROR, 0, 300, &ev));
    // The same state again: nothing.
    CHECK(wm_window_state((uint16_t)a, WM_STATE_MINIMIZED) == 0);
    CHECK(!event_for(WM_EV_STATE, a, 300, &ev));
    // Restored: STATE normal, focused again, the geometry as it was.
    CHECK(wm_window_state((uint16_t)a, WM_STATE_NORMAL) == 0);
    CHECK(state_event(a, WM_STATE_NORMAL, 1000));
    CHECK(wm_sync() == 0 && list() && listed(a) != NULL && listed(a)->focused
          && !listed(a)->minimized && listed(a)->r.x == 50 && listed(a)->r.y == 100);

    // Two windows: minimizing the focused one gives the focus to the other.
    int b2 = window("states 2", 300, 150, 120, 80, false);
    CHECK(b2 > 0 && event_for(WM_EV_FOCUS, b2, 1000, &ev) && ev.focus_in);
    CHECK(wm_window_state((uint16_t)b2, WM_STATE_MINIMIZED) == 0);
    CHECK(event_for(WM_EV_FOCUS, b2, 1000, &ev) && !ev.focus_in);
    CHECK(event_for(WM_EV_FOCUS, a, 1000, &ev) && ev.focus_in);
    CHECK(wm_sync() == 0 && list() && listed(a) != NULL && listed(a)->focused);

    // Refused: a popup, an unknown state, maximized for a fixed window,
    // another client's window.
    int pop = window(NULL, 10, 100, 50, 30, true);
    CHECK(pop > 0 && wm_window_state((uint16_t)pop, WM_STATE_MINIMIZED) == 0);
    CHECK(error_event(EINVAL, WM_WINDOW_STATE, pop, 1000));
    CHECK(wm_window_state((uint16_t)a, 3) == 0 && error_event(EINVAL, WM_WINDOW_STATE, a, 1000));
    wm_window_spec fs = { .x = 80, .y = 200, .w = 100, .h = 50, .fixed = true, .title = "fixed" };
    int f = wm_window_create(&fs);
    CHECK(f > 0 && wm_window_state((uint16_t)f, WM_STATE_MAXIMIZED) == 0);
    CHECK(error_event(EINVAL, WM_WINDOW_STATE, f, 1000));
    CHECK(listed_with(f, ", fixed"));
    CHECK(wm_window_state((uint16_t)f, WM_STATE_MINIMIZED) == 0 && state_event(f, WM_STATE_MINIMIZED, 1000));
    int pid = spawn_self("hold", "0");
    CHECK(pid > 0 && wait_client(pid, 2));
    wm_window_info *other = window_of(pid);
    CHECK(other != NULL);
    if (other != NULL) {
        int id = other->id;
        CHECK(wm_window_state((uint16_t)id, WM_STATE_MINIMIZED) == 0);
        CHECK(error_event(EPERM, WM_WINDOW_STATE, id, 1000));
    }
    CHECK(kill(pid, SIGTERM) == 0);
    wait_code(pid);
    CHECK(wait_client_gone(pid));

    CHECK(wm_window_destroy(pop) == 0 && wm_window_destroy(f) == 0);
    CHECK(wm_window_destroy(b2) == 0 && wm_window_destroy(a) == 0);
    CHECK(wm_sync() == 0);
}

// listed(win) has the focus within a second (the WM moves it on from a
// blocked window by the card's events, after a sync's echo).
static bool focused_soon(int win)
{
    for (long end = now_ms() + 1000; now_ms() < end; sleep_ms(50)) {
        if (wm_sync() == 0 && list() && listed(win) != NULL && listed(win)->focused)
            return true;
    }
    return false;
}

static int modal_window(int owner, bool modal, bool popup, int w, int h)
{
    wm_window_spec s = { .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = w, .h = h,
                         .modal = modal, .popup = popup, .owner = owner, .fixed = true,
                         .title = "dialog" };
    return wm_window_create(&s);
}

// Modal dialogs (task 9.2.12a): placement over the owner, focus, the list,
// refusals, the owner's states and destroy.
static void test_modal(void)
{
    const wm_info *s = wm_screen();
    wm_event ev;
    int a = window("owner", 100, 100, 300, 200, false);
    CHECK(a > 0 && event_for(WM_EV_FOCUS, a, 1000, &ev) && ev.focus_in);

    // Centered over the owner's frame; the focus goes to it, not the owner.
    int d = modal_window(a, true, false, 100, 50);
    CHECK(d > 0 && event_for(WM_EV_GEOMETRY, d, 1000, &ev));
    int ox = 100 - FRAME_LEFT, oy = 100 - FRAME_TOP;
    int ow = 300 + FRAME_LEFT + FRAME_RIGHT, oh = 200 + FRAME_TOP + FRAME_BOTTOM;
    int dw = 100 + FRAME_LEFT + FRAME_RIGHT, dh = 50 + FRAME_TOP + FRAME_BOTTOM;
    CHECK(ev.geometry.x == ox + (ow - dw) / 2 + FRAME_LEFT
          && ev.geometry.y == oy + (oh - dh) / 2 + FRAME_TOP);
    CHECK(event_for(WM_EV_FOCUS, d, 1000, &ev) && ev.focus_in);
    CHECK(focused_soon(d) && !listed(a)->focused);
    CHECK(!event_for(WM_EV_FOCUS, a, 300, &ev));   // the owner never told it has it
    CHECK(list() && listed(d) != NULL && listed(d)->modal && listed(d)->owner_window == a);
    char owned[32];
    snprintf(owned, sizeof owned, ", modal, owner %d", a);
    CHECK(listed_with(d, owned));

    // Refused: an owner without modal, a popup owner, modal with popup,
    // another client's owner; WINDOW_STATE on the dialog; a popup menu on
    // the blocked owner.
    errno = 0;
    CHECK(modal_window(a, false, false, 50, 30) < 0 && errno == EINVAL);
    int pop = window(NULL, 10, 100, 50, 30, true);
    errno = 0;
    CHECK(pop > 0 && modal_window(pop, true, false, 50, 30) < 0 && errno == EINVAL);
    errno = 0;
    CHECK(modal_window(0, true, true, 50, 30) < 0 && errno == EINVAL);
    CHECK(wm_window_destroy(pop) == 0);
    int pid = spawn_self("hold", "0");
    CHECK(pid > 0 && wait_client(pid, 2));
    wm_window_info *other = window_of(pid);
    CHECK(other != NULL);
    if (other != NULL) {
        errno = 0;
        CHECK(modal_window(other->id, true, false, 50, 30) < 0 && errno == EPERM);
    }
    CHECK(kill(pid, SIGTERM) == 0);
    wait_code(pid);
    CHECK(wait_client_gone(pid));
    CHECK(wm_window_state((uint16_t)d, WM_STATE_MINIMIZED) == 0);
    CHECK(error_event(EINVAL, WM_WINDOW_STATE, d, 1000));
    wm_menu_item item = { 0, 0, 1, 0, 0, "Item" };
    CHECK(wm_menu_popup((uint16_t)a, 5, 5, &item, 1) == 0);
    CHECK(error_event(EINVAL, WM_MENU_POPUP, a, 1000));

    // The owner minimized: the dialog with it; restored: both, the dialog focused.
    CHECK(wm_window_state((uint16_t)a, WM_STATE_MINIMIZED) == 0);
    CHECK(state_event(a, WM_STATE_MINIMIZED, 1000) && state_event(d, WM_STATE_MINIMIZED, 1000));
    CHECK(wm_sync() == 0 && list() && listed(a) != NULL && listed(a)->minimized
          && listed(d) != NULL && listed(d)->minimized);
    CHECK(wm_window_state((uint16_t)a, WM_STATE_NORMAL) == 0);
    CHECK(state_event(a, WM_STATE_NORMAL, 1000) && state_event(d, WM_STATE_NORMAL, 1000));
    CHECK(focused_soon(d) && !listed(a)->minimized && !listed(d)->minimized);
    CHECK(!listed(a)->focused);

    // No owner: centered on the work area (below the bar), blocks nothing.
    int f = modal_window(0, true, false, 100, 50);
    CHECK(f > 0 && event_for(WM_EV_GEOMETRY, f, 1000, &ev));
    CHECK(s != NULL && ev.geometry.x == (s->width - dw) / 2 + FRAME_LEFT
          && ev.geometry.y == BAR_H + (s->height - BAR_H - dh) / 2 + FRAME_TOP);
    CHECK(wm_window_destroy(f) == 0);

    // Destroying the owner destroys its dialog.
    CHECK(wm_window_destroy(a) == 0 && wm_sync() == 0 && list());
    CHECK(listed(a) == NULL && listed(d) == NULL);
    CHECK(!event_for(WM_EV_ERROR, 0, 300, &ev));
}

// `wm reload` rereads the theme: a bad value is logged, a good one isn't.
static void test_theme(void)
{
    const char *bad = "theme: wm.desktop = 99:";
    int before = file_count(LOG, bad);
    char *argv[] = { "wm", "reload", NULL };
    CHECK(ace_config_set("wm", "desktop", "99") == 0);
    int pid = spawn("/sys/wm/wm", argv, -1);
    CHECK(pid > 0 && wait_code(pid) == 0);
    CHECK(file_count(LOG, bad) == before + 1);
    CHECK(ace_config_unset("wm", "desktop") == 0);
    pid = spawn("/sys/wm/wm", argv, -1);
    CHECK(pid > 0 && wait_code(pid) == 0);
    CHECK(file_count(LOG, bad) == before + 1);
    CHECK(file_count(LOG, "theme reloaded") >= 2);
    CHECK(wm_theme_reload() == 0 && wm_sync() == 0);   // from the library too

    // The system monitor panel (9.18b): hidden and shown again, the WM stays up.
    CHECK(ace_config_set("wm", "show_monitor", "no") == 0);
    CHECK(wm_theme_reload() == 0 && wm_sync() == 0);
    CHECK(ace_config_set("wm", "show_monitor", "yes") == 0);
    CHECK(wm_theme_reload() == 0 && wm_sync() == 0 && list());
    CHECK(ace_config_unset("wm", "show_monitor") == 0);
}

// A client of another protocol version is refused.
static void test_old_version(void)
{
    int pid = spawn_self("old", NULL);
    CHECK(pid > 0 && wait_code(pid) == 0);
    char line[64];
    snprintf(line, sizeof line, "client %d refused: another protocol version", pid);
    CHECK(wm_sync() == 0 && file_has(LOG, line));
}

// WELCOME's max windows is the card's less the root and the WM's own four:
// the windows already there and the ones made here add up to it, and the WM
// refuses a window past it.
static void test_window_budget(void)
{
    const wm_info *s = wm_screen();
    CHECK(list());
    int others = nwindows;
    static int made[64];
    int n = 0;
    while (n < 64) {
        int id = window(NULL, 10 + n, 100, 8, 8, true);
        if (id < 0)
            break;
        made[n++] = id;
    }
    CHECK(errno == ENOSPC);
    CHECK(s != NULL && n + others == s->max_windows);
    for (int i = 0; i < n; i++)
        wm_window_destroy(made[i]);
    CHECK(wm_sync() == 0);
}

static void test_hang(void)
{
    long start = now_ms();
    int pid = spawn_self("hang", NULL);
    int status = 0;
    CHECK(pid > 0 && waitpid(pid, &status, 0) == pid);
    CHECK(WEXITSTATUS(status) == 128 + SIGTERM);   // kill ends with 128 + signal
    CHECK(now_ms() - start < 6000);
    char line[48];
    snprintf(line, sizeof line, "client %d gone: hung", pid);
    CHECK(file_has(LOG, line));
    snprintf(line, sizeof line, "client %d: SIGTERM", pid);
    CHECK(file_has(LOG, line));
}

// The card's info, asked on its events fd fd: false when no answer in 1 s.
static bool card_info(int fd, FcInfo *info)
{
    uint8_t b[16];
    int n = fc_info(b, sizeof b);
    if (n <= 0 || write(fd, b, (size_t)n) != n)
        return false;
    FcParser parser;
    fc_parser_init(&parser);
    for (long end = now_ms() + 1000; now_ms() < end;) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, 50) != 1)
            continue;
        uint8_t buf[256];
        ssize_t got = read(fd, buf, sizeof buf);
        for (ssize_t i = 0; i < got; i++) {
            FcEvent ev;
            if (fc_parser_feed(&parser, buf[i], &ev) && ev.type == FC_EV_INFO) {
                *info = ev.info;
                return true;
            }
        }
    }
    return false;
}

static void shot_sink(void *ctx, const uint8_t *bytes, size_t len)
{
    (void)ctx, (void)bytes, (void)len;
}

static bool lost_soon(int ms)
{
    wm_event ev;
    return event_for(WM_EV_LOST, 0, ms, &ev);
}

// Full screen (task 9.17d): the WM lends the card to the focused window's
// program and takes it back.
static void test_fullscreen(void)
{
    // Another program's window: EPERM.
    int pid = spawn_self("hold", "0");
    CHECK(pid > 0 && wait_client(pid, 2));
    wm_window_info *theirs = window_of(pid);
    CHECK(theirs != NULL);
    if (theirs != NULL) {
        errno = 0;
        CHECK(wm_fullscreen(theirs->id, true) == -1 && errno == EPERM);
    }
    kill(pid, SIGTERM);
    wait_code(pid);
    CHECK(wait_client_gone(pid));

    int other = window("other", WM_PLACE_AUTO, WM_PLACE_AUTO, 100, 50, false);
    int win = window("full", WM_PLACE_AUTO, WM_PLACE_AUTO, 120, 60, false);
    CHECK(other > 0 && win > 0 && focused_soon(win));
    errno = 0;
    CHECK(wm_fullscreen(other, true) == -1 && errno == EPERM);   // not focused
    errno = 0;
    CHECK(wm_fullscreen(win, false) == -1 && errno == EINVAL);   // not holding it

    CHECK(wm_fullscreen(win, true) == 0);
    errno = 0;
    CHECK(wm_fullscreen(win, true) == -1 && errno == EBUSY);     // on twice
    errno = 0;
    CHECK(wm_shot(WM_SHOT_SCREEN, shot_sink, NULL) == -1 && errno == EBUSY);
    char line[64];
    snprintf(line, sizeof line, "card lent to client %d (window %d)", (int)getpid(), win);
    CHECK(file_has(LOG, line));

    // The card is this program's: its events, a mode switch.
    int fd = ace_gpu_open(ACE_GPU_EVENTS);
    CHECK(fd >= 0);
    if (fd >= 0) {
        FcInfo info;
        CHECK(card_info(fd, &info));
        uint8_t b[16];
        int n = fc_mode_switch(b, sizeof b, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
        CHECK(n > 0 && write(fd, b, (size_t)n) == n);
        CHECK(card_info(fd, &info) && info.mode == FC_MODE_DOUBLE
              && info.resolution == FC_RESOLUTION_320X240);
        close(fd);
    }

    // Meanwhile other programs' drawing is accepted (and dropped), their
    // requests answered.
    uint8_t b[64];
    CHECK(wm_draw(other, b, drawing(b, sizeof b, 1)) == 0 && wm_sync() == 0);
    pid = spawn_self("child", NULL);
    CHECK(pid > 0 && wait_code(pid) == 0);
    CHECK(!event_for(WM_EV_ERROR, 0, 300, &(wm_event){ 0 }));

    CHECK(wm_fullscreen(win, false) == 0);
    CHECK(lost_soon(2000));
    CHECK(list() && listed(win) != NULL && listed(other) != NULL);
    snprintf(line, sizeof line, "card back from client %d", (int)getpid());
    CHECK(file_has(LOG, line));
    CHECK(file_has(LOG, "the card is back from full screen"));

    // A holder killed while it has the card: the WM takes it back.
    pid = spawn_self("full", NULL);
    CHECK(pid > 0);
    snprintf(line, sizeof line, "card lent to client %d", pid);
    bool lent = false;
    for (long end = now_ms() + 3000; !lent && now_ms() < end; sleep_ms(50))
        lent = file_has(LOG, line);
    CHECK(lent);
    CHECK(kill(pid, SIGKILL) == 0);
    wait_code(pid);
    CHECK(lost_soon(2000));
    CHECK(wait_client_gone(pid));
    snprintf(line, sizeof line, "card back from client %d (it is gone)", pid);
    CHECK(file_has(LOG, line));
    CHECK(wm_draw(win, b, drawing(b, sizeof b, 2)) == 0 && wm_sync() == 0);
    CHECK(wm_window_destroy(other) == 0 && wm_window_destroy(win) == 0 && wm_sync() == 0);
}

// ---- Double-buffered windows and frame events (task 9.17f1) --------------------

static int game_window(const char *title, int x, int y, bool frames)
{
    wm_window_spec s = { .x = x, .y = y, .w = 320, .h = 240, .title = title,
                         .double_buffer = true, .frames = frames };
    return wm_window_create(&s);
}

// One frame: clear + swap, in one batch.
static size_t frame_batch(uint8_t *b, size_t max, int win, int i)
{
    size_t n = 0;
    n += (size_t)fc_clear(b + n, max - n, (uint8_t)(i % 16));
    n += (size_t)fc_swap_window(b + n, max - n, (uint16_t)win);
    return n;
}

static bool error_soon(int ms, wm_event *ev)
{
    return event_for(WM_EV_ERROR, 0, ms, ev);
}

static void test_double(void)
{
    wm_event ev;
    uint8_t b[64];
    int win = game_window("double", WM_PLACE_AUTO, WM_PLACE_AUTO, true);
    CHECK(win > 0 && event_for(WM_EV_GEOMETRY, win, 2000, &ev));
    CHECK(card_expose_for(win, 2000));
    CHECK(wm_sync() == 0 && !error_soon(300, &ev));
    CHECK(file_has(LOG, "back buffer on (320x240)"));

    // 30 frames: an event each, in order, at 60 or 30 fps.
    for (int i = 0; i < 30; i++)
        CHECK(wm_draw(win, b, frame_batch(b, sizeof b, win, i)) == 0);
    int frames = 0, first = 0, last = 0, ordered = 0;
    long start = now_ms();
    while (frames < 30 && event_for(WM_EV_FRAME, win, 1000, &ev)) {
        if (frames == 0)
            first = ev.frame.vsync;
        else
            ordered += (int16_t)(ev.frame.vsync - last) > 0;
        last = ev.frame.vsync;
        frames++;
    }
    CHECK(frames == 30 && ordered == 29);
    int span = (uint16_t)(last - first);
    CHECK(frames == 30 && span <= 29 * 2);
    printf("wmtest: double: 30 frames in %ld ms, %d VSyncs\n", now_ms() - start, span);

    // The client part's x is even, also after a move to an odd x.
    CHECK(wm_window_configure(win, 101, 100, 320, 240) == 0);
    bool even = false;
    while (event_for(WM_EV_GEOMETRY, win, 500, &ev)) {
        if (ev.geometry.x % 2 == 0 && ev.geometry.y == 100)
            even = true;
    }
    CHECK(even);
    CHECK(wm_sync() == 0 && list());
    wm_window_info *info = NULL;
    for (int i = 0; i < nwindows && i < 64; i++)
        info = windows[i].id == win ? &windows[i] : info;
    CHECK(info != NULL && info->r.x % 2 == 0);

    // Scrolling into the window raises no error.
    size_t n = (size_t)fc_scroll(b, sizeof b, 0, -8, 0);
    CHECK(wm_draw(win, b, n) == 0 && wm_sync() == 0 && !error_soon(200, &ev));

    // Minimized: the drawing is dropped, swap included: no event, no error.
    CHECK(wm_window_state((uint16_t)win, WM_STATE_MINIMIZED) == 0);
    CHECK(state_event(win, WM_STATE_MINIMIZED, 1000));
    CHECK(wm_draw(win, b, frame_batch(b, sizeof b, win, 1)) == 0 && wm_sync() == 0);
    CHECK(!event_for(WM_EV_FRAME, win, 400, &ev) && !error_soon(100, &ev));
    CHECK(wm_window_destroy(win) == 0 && wm_sync() == 0);

    // Without WM_WINDOW_FRAMES: swaps, but no events.
    win = game_window("quiet", WM_PLACE_AUTO, WM_PLACE_AUTO, false);
    CHECK(win > 0 && card_expose_for(win, 2000));
    CHECK(wm_draw(win, b, frame_batch(b, sizeof b, win, 2)) == 0 && wm_sync() == 0);
    CHECK(!event_for(WM_EV_FRAME, win, 400, &ev));
    CHECK(wm_window_destroy(win) == 0 && wm_sync() == 0);

    // Memory: windows are made until one is refused (ENOMEM); it still draws.
    int wins[10], count = 0, refused = 0;
    for (; count < 10 && refused == 0; count++) {
        wins[count] = game_window("memory", WM_PLACE_AUTO, WM_PLACE_AUTO, true);
        CHECK(wins[count] > 0);
        CHECK(wm_sync() == 0);
        if (error_soon(300, &ev) && ev.error.err == ENOMEM && ev.error.id == wins[count]
            && ev.error.msg_type == WM_WINDOW_CREATE)
            refused = wins[count];
    }
    CHECK(refused != 0);
    if (refused != 0) {
        CHECK(wm_draw(refused, b, frame_batch(b, sizeof b, refused, 3)) == 0 && wm_sync() == 0);
        CHECK(!error_soon(300, &ev));
    }
    for (int i = 0; i < count; i++)
        CHECK(wm_window_destroy(wins[i]) == 0);
    CHECK(wm_sync() == 0);
    win = game_window("again", WM_PLACE_AUTO, WM_PLACE_AUTO, true);   // the memory is back
    CHECK(win > 0 && wm_sync() == 0 && !error_soon(300, &ev));
    CHECK(wm_window_destroy(win) == 0 && wm_sync() == 0);
}

static void test_wm_killed(void)
{
    CHECK(!file_has(LOG, "out of sync"));   // no card errors all along
    int pid = spawn_self("wait", NULL);
    CHECK(pid > 0 && wait_client(pid, 0));
    CHECK(kill(wm_pid, SIGTERM) == 0);
    wait_code(wm_pid);
    CHECK(wait_code(pid) == 0);   // its wm_event_next: ECONNRESET
    wm_event ev;
    int r;
    long end = now_ms() + 2000;
    while ((r = wm_event_next(&ev, 500)) == 1 && now_ms() < end) {
    }   // events still waiting come first
    CHECK(r == -1 && errno == ECONNRESET);
    wm_disconnect();
    CHECK(!exists("/mq/wm"));
}

int main(int argc, char **argv)
{
    if (argc >= 2) {
        if (strcmp(argv[1], "child") == 0)
            return child_draw();
        if (strcmp(argv[1], "hold") == 0 && argc == 3)
            return child_hold(atoi(argv[2]));
        if (strcmp(argv[1], "half") == 0)
            return child_half();
        if (strcmp(argv[1], "hang") == 0)
            return child_hang();
        if (strcmp(argv[1], "wait") == 0)
            return child_wait();
        if (strcmp(argv[1], "old") == 0)
            return child_old();
        if (strcmp(argv[1], "full") == 0)
            return child_full();
        fprintf(stderr, "usage: wmtest [child | hold FONTS | half | hang | wait | old | full]\n");
        return 2;
    }
    if (exists("/mq/wm")) {
        fprintf(stderr, "wmtest: a window manager is running already; stop it first\n");
        return 1;
    }
    test_start();
    test_connect();
    test_window();
    test_draw();
    test_two_children();
    test_ownership_and_death();
    test_slots();
    test_upload();
    test_half();
    test_list();
    test_menus();
    test_popup_menus();
    test_bar_strip();
    test_states();
    test_modal();
    test_theme();
    test_old_version();
    test_window_budget();
    test_hang();
    test_fullscreen();
    test_double();
    test_wm_killed();
    if (failed > 0 && wm_pid > 0)
        kill(wm_pid, SIGTERM);
    else
        unlink(LOG);   // kept when something failed
    printf("wmtest: %d passed, %d failed\n", passed, failed);
    return failed > 0;
}
