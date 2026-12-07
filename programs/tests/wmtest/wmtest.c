// wmtest: checks the window manager and its client library (task 9.0.3).
// Needs the graphics card, and no WM running: it starts /sys/wm itself,
// with its log in wmtest.log (sh has no 2>), and kills it at the end.
// Prints one line per failed check and a summary.
// wmtest child: draws 200 batches into its own window, then syncs.
// wmtest hold FONTS: 2 windows, an image slot and FONTS font slots; waits.
// wmtest half: a raw client that sends the first message of a batch, exits.
// wmtest hang: a raw client that sends 100 SYNCs and never reads; exits 0
//   if the WM drops it (POLLHUP) within 5 s.
// wmtest wait: waits for events; exits 0 when the WM goes (ECONNRESET).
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
    return spawn("/sys/tests/wmtest", argv, -1);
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

static int raw_connect(raw_t *r)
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
    wm_msg m = { .type = WM_HELLO, .hello = { WM_PROTO_VERSION, (uint32_t)getpid() } };
    uint8_t buf[WM_IN_MSGSIZE];
    int n = wm_pack(&m, buf, sizeof buf);
    mq_send(hello, (const char *)buf, (size_t)n, 0);
    mq_close(hello);
    ssize_t got = mq_receive(r->in, (char *)buf, sizeof buf, NULL);   // WELCOME
    mq_unlink(out_name);
    mq_unlink(in_name);
    return got > 0 && buf[0] == WM_WELCOME ? 0 : -1;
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
    long start = now_ms();
    while (now_ms() - start < 6000) {
        struct pollfd p = { .fd = r.in, .events = 0 };
        if (poll(&p, 1, 100) == 1 && (p.revents & POLLHUP)) {
            return now_ms() - start <= 5000 ? 0 : 3;
        }
    }
    return 4;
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

// ---- Checks ---------------------------------------------------------------

static void test_start(void)
{
    errno = 0;
    CHECK(wm_connect() == -1 && errno == ENOENT);   // no WM yet

    int log = open(LOG, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    CHECK(log >= 0);
    char *argv[] = { "wm", NULL };
    wm_pid = spawn("/sys/wm", argv, log);
    close(log);
    CHECK(wm_pid > 0);
    long end = now_ms() + 3000;
    while (!exists("/mq/wm") && now_ms() < end)
        sleep_ms(50);
    CHECK(exists("/mq/wm"));

    // A second WM refuses to start.
    int log2 = open(LOG2, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int pid = spawn("/sys/wm", argv, log2);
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
    int pid = spawn("/sys/wm", argv, out);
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

static void test_hang(void)
{
    long start = now_ms();
    int pid = spawn_self("hang", NULL);
    CHECK(pid > 0 && wait_code(pid) == 0);
    CHECK(now_ms() - start < 8000);
    char line[48];
    snprintf(line, sizeof line, "client %d gone: hung", pid);
    CHECK(file_has(LOG, line));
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
        fprintf(stderr, "usage: wmtest [child | hold FONTS | half | hang | wait]\n");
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
    test_hang();
    test_wm_killed();
    if (failed > 0 && wm_pid > 0)
        kill(wm_pid, SIGTERM);
    else
        unlink(LOG);   // kept when something failed
    printf("wmtest: %d passed, %d failed\n", passed, failed);
    return failed > 0;
}
