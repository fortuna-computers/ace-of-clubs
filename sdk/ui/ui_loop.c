// The library and its loop (ui_internal.h): ui_init/ui_exit, ui_run,
// ui_dispatch, fd watches and timers.
#include "ui_internal.h"

#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>

#include "wm_client.h"

WM_GUI_PROGRAM();   // File Manager runs programs with sdk/ui without a terminal (9.22)

#define EVENTS_PER_DISPATCH 64   // the rest waits for the next round (the fd stays ready)

typedef struct {
    int id;
    int fd;
    short events;
    ui_fd_cb cb;
    void *user;
} watch_t;

typedef struct {
    int id;
    long due;           // uib_now_ms
    int interval;
    bool repeat;
    unsigned round;     // the dispatch round it last ran in
    ui_timer_cb cb;
    void *user;
} timer_entry;

static struct {
    watch_t *w;
    int nw, capw;
    timer_entry *t;
    int nt, capt;
    int next_id;
    unsigned round;
} loop;

// ---- Init and exit ---------------------------------------------------------------

int ui_init(void)
{
    if (ui_g.connected)
        return ui__fail("ui_init", EISCONN, "already initialized");
    ui__theme_defaults();
    if (uib_connect() < 0)
        return ui__fail("ui_init", errno, "can't reach the window manager: %s",
                        strerror(errno));
    if (ui__theme_fetch() < 0) {
        int err = errno;
        uib_disconnect();
        errno = err;
        return -1;
    }
    ui_g.connected = true;
    return 0;
}

void ui_exit(void)
{
    ui__dialogs_abort_all(ECANCELED);
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next)
        ui__destroy_tree(r);
    int depth = ui_g.depth;
    ui_g.depth = 0;
    ui__reap();
    ui_g.depth = depth;
    free(loop.w);
    free(loop.t);
    loop = (typeof(loop)){ 0 };
    ui__paint_free();
    ui__menu_reset();
    ui__drag_reset();
    ui__art_reset();
    ui__font_reset();
    if (ui_g.connected)
        uib_disconnect();
    ui_g = (ui_state){ 0 };
}

int ui_fd(void)
{
    return ui_g.connected ? uib_fd() : -1;
}

void ui_quit(void)
{
    ui_g.quit = true;
}

// ---- Fd watches -------------------------------------------------------------------

int ui_watch_fd(int fd, short events, ui_fd_cb cb, void *user)
{
    if (fd < 0 || cb == NULL)
        return ui__fail("ui_watch_fd", EINVAL, "fd %d, callback %s", fd, cb ? "set" : "NULL");
    if (loop.nw == loop.capw) {
        int cap = loop.capw ? loop.capw * 2 : 4;
        watch_t *w = realloc(loop.w, (size_t)cap * sizeof *w);
        if (w == NULL)
            return ui__fail("ui_watch_fd", ENOMEM, "out of memory");
        loop.w = w;
        loop.capw = cap;
    }
    int id = ++loop.next_id;
    loop.w[loop.nw++] = (watch_t){ id, fd, events, cb, user };
    return id;
}

int ui_unwatch_fd(int id)
{
    for (int i = 0; i < loop.nw; i++) {
        if (loop.w[i].id == id) {
            memmove(&loop.w[i], &loop.w[i + 1], (size_t)(loop.nw - i - 1) * sizeof loop.w[0]);
            loop.nw--;
            return 0;
        }
    }
    return ui__fail("ui_unwatch_fd", EINVAL, "no watch %d", id);
}

// Call the watches whose fds are ready now.
static void run_watches(void)
{
    if (loop.nw == 0)
        return;
    int n = loop.nw;
    struct pollfd *p = malloc((size_t)n * sizeof *p);
    int *ids = malloc((size_t)n * sizeof *ids);
    if (p == NULL || ids == NULL) {
        free(p);
        free(ids);
        return;
    }
    for (int i = 0; i < n; i++) {
        p[i] = (struct pollfd){ .fd = loop.w[i].fd, .events = loop.w[i].events };
        ids[i] = loop.w[i].id;
    }
    if (poll(p, (nfds_t)n, 0) > 0) {
        for (int i = 0; i < n; i++) {
            if (p[i].revents == 0)
                continue;
            // Still watched? (a callback may have removed it)
            for (int j = 0; j < loop.nw; j++) {
                if (loop.w[j].id == ids[i]) {
                    watch_t w = loop.w[j];
                    ui_g.depth++;
                    w.cb(w.fd, p[i].revents, w.user);
                    ui_g.depth--;
                    break;
                }
            }
        }
    }
    free(p);
    free(ids);
}

// ---- Timers -----------------------------------------------------------------------

int ui_timer(int ms, bool repeat, ui_timer_cb cb, void *user)
{
    if (ms < 0 || cb == NULL || (repeat && ms == 0))
        return ui__fail("ui_timer", EINVAL, "%d ms%s, callback %s", ms,
                        repeat ? " repeating" : "", cb ? "set" : "NULL");
    if (loop.nt == loop.capt) {
        int cap = loop.capt ? loop.capt * 2 : 4;
        timer_entry *t = realloc(loop.t, (size_t)cap * sizeof *t);
        if (t == NULL)
            return ui__fail("ui_timer", ENOMEM, "out of memory");
        loop.t = t;
        loop.capt = cap;
    }
    int id = ++loop.next_id;
    loop.t[loop.nt++] = (timer_entry){ .id = id, .due = uib_now_ms() + ms, .interval = ms,
                                    .repeat = repeat, .round = loop.round, .cb = cb,
                                    .user = user };
    return id;
}

int ui_timer_cancel(int id)
{
    for (int i = 0; i < loop.nt; i++) {
        if (loop.t[i].id == id) {
            loop.t[i] = loop.t[--loop.nt];
            return 0;
        }
    }
    return ui__fail("ui_timer_cancel", EINVAL, "no timer %d", id);
}

// Run each due timer once, in order of due time.
static void run_timers(void)
{
    loop.round++;
    long now = uib_now_ms();
    for (;;) {
        int pick = -1;
        for (int i = 0; i < loop.nt; i++) {
            timer_entry *t = &loop.t[i];
            if (t->due > now || t->round == loop.round)
                continue;
            if (pick < 0 || t->due < loop.t[pick].due
                || (t->due == loop.t[pick].due && t->id < loop.t[pick].id))
                pick = i;
        }
        if (pick < 0)
            return;
        timer_entry t = loop.t[pick];
        if (t.repeat) {
            loop.t[pick].round = loop.round;
            loop.t[pick].due += t.interval;
            if (loop.t[pick].due <= now)   // fell behind: no burst to catch up
                loop.t[pick].due = now + t.interval;
        } else {
            loop.t[pick] = loop.t[--loop.nt];
        }
        ui_g.depth++;
        t.cb(t.id, t.user);
        ui_g.depth--;
    }
}

int ui_next_timeout(void)
{
    if (loop.nt == 0)
        return -1;
    long now = uib_now_ms(), next = LONG_MAX;
    for (int i = 0; i < loop.nt; i++) {
        if (loop.t[i].due < next)
            next = loop.t[i].due;
    }
    long left = next - now;
    return left < 0 ? 0 : left > INT_MAX ? INT_MAX : (int)left;
}

// ---- Dispatch and run ----------------------------------------------------------------

int ui_dispatch(void)
{
    if (!ui_g.connected)
        return ui__fail("ui_dispatch", ENOTCONN, "ui_init has not been called");
    int err = 0;
    ui_g.depth++;
    for (int i = 0; i < EVENTS_PER_DISPATCH; i++) {
        wm_event ev;
        int r = uib_event_next(&ev);
        if (r < 0) {
            err = errno;
            if (err == ECONNRESET)
                ui__dialogs_abort_all(ECONNRESET);
            break;
        }
        if (r == 0)
            break;
        ui__window_event(&ev);
    }
    run_watches();
    run_timers();
    ui_g.depth--;
    ui__reap();
    if (err == 0)
        ui__flush();
    if (err != 0) {
        errno = err;
        return -1;
    }
    return 0;
}

int ui_run(void)
{
    if (!ui_g.connected)
        return ui__fail("ui_run", ENOTCONN, "ui_init has not been called");
    for (;;) {
        if (ui_dispatch() < 0)
            return -1;
        if (ui_g.quit || ui__live_windows() == 0)
            break;
        if (ui__loop_wait("ui_run") < 0)
            return -1;
    }
    ui_g.quit = false;
    return 0;
}

int ui__loop_wait(const char *fn)
{
    int n = loop.nw + 1;
    struct pollfd *p = malloc((size_t)n * sizeof *p);
    if (p == NULL)
        return ui__fail(fn, ENOMEM, "out of memory");
    p[0] = (struct pollfd){ .fd = uib_fd(), .events = POLLIN };
    for (int i = 0; i < loop.nw; i++)
        p[i + 1] = (struct pollfd){ .fd = loop.w[i].fd, .events = loop.w[i].events };
    int r = poll(p, (nfds_t)n, ui_next_timeout());
    free(p);
    if (r < 0 && errno != EINTR)
        return ui__fail(fn, errno, "poll: %s", strerror(errno));
    return 0;
}
