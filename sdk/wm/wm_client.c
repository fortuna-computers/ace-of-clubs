// The window manager's client library (wm_client.h): a connection is two
// message queues this program creates, /wm.<pid>.out (requests and
// drawing) and /wm.<pid>.in (replies and events), announced to the WM with
// HELLO on /wm. Both names are unlinked once the WM has opened them, so
// either side sees POLLHUP when the other closes.
#include "wm_client.h"

#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SEND_STEP_MS 200     // a blocked send checks for a gone WM this often
#define CONNECT_MS 1000

static struct {
    bool connected;
    bool reset;              // the WM closed its side
    mqd_t out, in;
    wm_info info;
    uint16_t req;
    // Events that came while a call waited for its reply, oldest first.
    wm_event *fifo;
    size_t head, count, cap;
    // wm_list's sink while it runs.
    wm_client_info *list_c;
    wm_window_info *list_w;
    int list_nc, list_nw, list_clients, list_windows;
    // wm_theme_get's sink while it runs.
    uint8_t *theme;
    int theme_max, theme_count;
    // wm_clip_get's sink while it runs: CLIP_DATA of clip_req appended.
    bool clip_on, clip_bad;
    uint16_t clip_req;
    uint8_t *clip;
    size_t clip_len, clip_cap;
    // wm_shot's sink while it runs: SHOT_DATA of shot_req passed on.
    bool shot_on;
    uint16_t shot_req;
    wm_shot_sink shot_sink;
    void *shot_ctx;
} conn = { .out = -1, .in = -1 };

static uint8_t send_buf[WM_OUT_MSGSIZE];

static int fail(int err)
{
    errno = err;
    return -1;
}

static void deadline_in(struct timespec *t, int ms)
{
    clock_gettime(CLOCK_REALTIME, t);
    t->tv_sec += ms / 1000;
    t->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t->tv_nsec >= 1000000000L) {
        t->tv_sec++;
        t->tv_nsec -= 1000000000L;
    }
}

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

// The WM closed its side of the queues.
static bool hung_up(void)
{
    struct pollfd p = { .fd = conn.in, .events = POLLIN };
    return poll(&p, 1, 0) == 1 && (p.revents & POLLHUP) && !(p.revents & POLLIN);
}

static int check_connected(void)
{
    if (!conn.connected)
        return fail(ENOTCONN);
    if (conn.reset)
        return fail(ECONNRESET);
    return 0;
}

// Send one packed message on .out, waiting while it is full (the WM is
// behind), but not for a WM that's gone.
static int send_bytes(const uint8_t *buf, size_t n)
{
    for (;;) {
        struct timespec t;
        deadline_in(&t, SEND_STEP_MS);
        if (mq_timedsend(conn.out, (const char *)buf, n, 0, &t) == 0)
            return 0;
        if (errno != ETIMEDOUT)
            return -1;
        if (hung_up()) {
            conn.reset = true;
            return fail(ECONNRESET);
        }
    }
}

static int send_msg(const wm_msg *m)
{
    int n = wm_pack(m, send_buf, sizeof send_buf);
    if (n < 0)
        return fail(EINVAL);
    return send_bytes(send_buf, (size_t)n);
}

// ---- Events -----------------------------------------------------------

static int fifo_push(const wm_event *ev)
{
    if (conn.count == conn.cap) {
        size_t cap = conn.cap ? conn.cap * 2 : 32;
        wm_event *f = malloc(cap * sizeof *f);
        if (f == NULL)
            return -1;   // the event is lost: out of memory
        for (size_t i = 0; i < conn.count; i++)
            f[i] = conn.fifo[(conn.head + i) % conn.cap];
        free(conn.fifo);
        conn.fifo = f;
        conn.head = 0;
        conn.cap = cap;
    }
    conn.fifo[(conn.head + conn.count) % conn.cap] = *ev;
    conn.count++;
    return 0;
}

static bool fifo_pop(wm_event *ev)
{
    if (conn.count == 0)
        return false;
    *ev = conn.fifo[conn.head];
    conn.head = (conn.head + 1) % conn.cap;
    conn.count--;
    return true;
}

// An event message as a wm_event; false for other messages (or a card
// event that doesn't parse).
static bool to_event(const wm_msg *m, wm_event *ev)
{
    memset(ev, 0, sizeof *ev);
    ev->window = m->id;
    switch (m->type) {
    case WM_CARD_EVENT: {
        FcParser p;
        fc_parser_init(&p);
        bool done = false;
        for (size_t i = 0; i < m->card.len; i++)
            done = fc_parser_feed(&p, m->card.bytes[i], &ev->card);
        if (!done)
            return false;
        ev->window = ev->card.window;
        if (ev->card.type == FC_EV_FRAME_SHOWN) {   // not a card event for the program
            uint16_t vsync = ev->card.frame_shown.vsync, window = ev->card.window;
            memset(ev, 0, sizeof *ev);
            ev->type = WM_EV_FRAME;
            ev->window = window;
            ev->frame.window = window;
            ev->frame.vsync = vsync;
            return true;
        }
        ev->type = WM_EV_CARD;
        return true;
    }
    case WM_GEOMETRY:
        ev->type = WM_EV_GEOMETRY;
        ev->geometry = m->geometry;
        return true;
    case WM_FOCUS:
        ev->type = WM_EV_FOCUS;
        ev->focus_in = m->on;
        return true;
    case WM_CLOSE_REQUESTED:
        ev->type = WM_EV_CLOSE_REQUESTED;
        return true;
    case WM_LOST:
        ev->type = WM_EV_LOST;
        return true;
    case WM_POPUP_OUTSIDE:
        ev->type = WM_EV_POPUP_OUTSIDE;
        return true;
    case WM_THEME_CHANGED:
        ev->type = WM_EV_THEME_CHANGED;
        return true;
    case WM_SCREEN:
        conn.info = (wm_info){ m->welcome.width, m->welcome.height, m->welcome.max_windows };
        ev->type = WM_EV_SCREEN;
        return true;
    case WM_STATE:
        ev->type = WM_EV_STATE;
        ev->state.window = m->id;
        ev->state.state = m->state;
        return true;
    case WM_MENU:
        ev->type = WM_EV_MENU;
        ev->menu.window = m->id;
        ev->menu.id = m->menu_id;
        return true;
    case WM_MENU_POPUP_DONE:
        ev->type = WM_EV_MENU_POPUP_DONE;
        ev->popup_done.window = m->id;
        ev->popup_done.picked = m->popup_done.picked != 0;
        ev->popup_done.id = m->popup_done.item;
        return true;
    case WM_ERROR:
        ev->type = WM_EV_ERROR;
        ev->window = 0;
        ev->error.err = m->error.err;
        ev->error.msg_type = m->error.msg_type;
        ev->error.id = m->id;
        return true;
    default:
        return false;
    }
}

static void list_item(const wm_msg *m)
{
    if (m->type == WM_LIST_CLIENT) {
        int i = conn.list_clients++;
        if (i < conn.list_nc) {
            conn.list_c[i] = (wm_client_info){
                .pid = (int)m->list_client.pid,
                .self = m->list_client.pid == (uint32_t)getpid(),
                .windows = m->list_client.windows, .images = m->list_client.images,
                .fonts = m->list_client.fonts, .in_fill = m->list_client.in_fill,
                .merged = m->list_client.merged, .dropped = m->list_client.dropped,
            };
        }
    } else {
        int i = conn.list_windows++;
        if (i < conn.list_nw) {
            wm_window_info *w = &conn.list_w[i];
            *w = (wm_window_info){
                .id = m->id, .owner = (int)m->list_window.owner, .r = m->list_window.r,
                .popup = (m->list_window.flags & WM_LIST_POPUP) != 0,
                .focused = (m->list_window.flags & WM_LIST_FOCUSED) != 0,
                .motion = (m->list_window.flags & WM_LIST_MOTION) != 0,
                .menus = (m->list_window.flags & WM_LIST_MENUS) != 0,
                .minimized = (m->list_window.flags & WM_LIST_MINIMIZED) != 0,
                .maximized = (m->list_window.flags & WM_LIST_MAXIMIZED) != 0,
                .fixed = (m->list_window.flags & WM_LIST_FIXED) != 0,
                .modal = (m->list_window.flags & WM_LIST_MODAL) != 0,
                .owner_window = m->list_window.owner_window,
            };
            strcpy(w->title, m->list_window.title);
        }
    }
}

// A CLIP_DATA for wm_clip_get: appended, while it fits WM_CLIP_MAX (more
// is the WM's mistake, EPROTO once the REPLY comes).
static void clip_data(const wm_msg *m)
{
    if (!conn.clip_on || m->req != conn.clip_req || conn.clip_bad)
        return;
    size_t n = m->clip_data.len;
    if (n > WM_CLIP_MAX - conn.clip_len) {
        fprintf(stderr, "wm_clip_get: the WM sent more than %d bytes\n", WM_CLIP_MAX);
        conn.clip_bad = true;
        return;
    }
    if (conn.clip_len + n + 1 > conn.clip_cap) {
        size_t cap = conn.clip_cap * 2;
        if (cap < conn.clip_len + n + 1)
            cap = conn.clip_len + n + 1;
        if (cap < 256)
            cap = 256;
        uint8_t *p = realloc(conn.clip, cap);
        if (p == NULL) {
            fprintf(stderr, "wm_clip_get: out of memory for %zu bytes\n", cap);
            conn.clip_bad = true;
            return;
        }
        conn.clip = p;
        conn.clip_cap = cap;
    }
    memcpy(conn.clip + conn.clip_len, m->clip_data.data, n);
    conn.clip_len += n;
}

// Read one message from .in, waiting up to timeout_ms (-1: forever).
// Returns 1 with *m (its bytes in buf), 0 on timeout, -1/errno.
static int receive(wm_msg *m, uint8_t *buf, int timeout_ms)
{
    struct pollfd p = { .fd = conn.in, .events = POLLIN };
    int n = poll(&p, 1, timeout_ms);
    if (n < 0)
        return -1;
    if (n == 0)
        return 0;
    if (!(p.revents & POLLIN)) {
        conn.reset = true;   // POLLHUP and nothing left
        return fail(ECONNRESET);
    }
    ssize_t len = mq_receive(conn.in, (char *)buf, WM_IN_MSGSIZE, NULL);
    if (len < 0)
        return errno == EAGAIN ? 0 : -1;
    if (wm_unpack(buf, (size_t)len, m) != 0)
        return 0;   // not one we know: skipped
    return 1;
}

// Wait for the REPLY to req, keeping the events that come meanwhile.
// Returns the reply's status (0 or an errno), its value in *value; or -1
// and errno.
static int wait_reply(uint16_t req, uint16_t *value)
{
    uint8_t buf[WM_IN_MSGSIZE];
    for (;;) {
        wm_msg m;
        int r = receive(&m, buf, -1);
        if (r < 0)
            return -1;
        if (r == 0)
            continue;
        if (m.type == WM_REPLY) {
            if (m.req != req)
                continue;   // a reply nobody waits for anymore
            if (value != NULL)
                *value = m.reply.value;
            return m.reply.status;
        }
        if (m.type == WM_LIST_CLIENT || m.type == WM_LIST_WINDOW) {
            list_item(&m);
            continue;
        }
        if (m.type == WM_CLIP_DATA) {
            clip_data(&m);
            continue;
        }
        if (m.type == WM_SHOT_DATA) {
            if (conn.shot_on && m.req == conn.shot_req)
                conn.shot_sink(conn.shot_ctx, m.shot_data.data, m.shot_data.len);
            continue;
        }
        if (m.type == WM_THEME) {
            conn.theme_count = m.theme.count;
            int n = m.theme.count < conn.theme_max ? m.theme.count : conn.theme_max;
            if (n > 0)
                memcpy(conn.theme, m.theme.colors, (size_t)n);
            continue;
        }
        wm_event ev;
        if (to_event(&m, &ev))
            fifo_push(&ev);
    }
}

// Send a request that gets a REPLY and wait for it: its value (>= 0), or
// -1 and errno (the reply's status).
static int request(wm_msg *m)
{
    if (check_connected() < 0)
        return -1;
    m->req = ++conn.req;
    if (send_msg(m) < 0)
        return -1;
    uint16_t value = 0;
    int status = wait_reply(m->req, &value);
    if (status < 0)
        return -1;
    if (status > 0)
        return fail(status);
    return value;
}

static int post(const wm_msg *m)
{
    if (check_connected() < 0)
        return -1;
    return send_msg(m);
}

int wm_event_next(wm_event *ev, int timeout_ms)
{
    if (!conn.connected)
        return fail(ENOTCONN);
    if (fifo_pop(ev))
        return 1;
    if (conn.reset)
        return fail(ECONNRESET);
    long end = now_ms() + timeout_ms;
    uint8_t buf[WM_IN_MSGSIZE];
    for (;;) {
        int left = timeout_ms < 0 ? -1 : (int)(end - now_ms());
        if (timeout_ms >= 0 && left < 0)
            left = 0;
        wm_msg m;
        int r = receive(&m, buf, left);
        if (r < 0)
            return -1;
        if (r == 1 && to_event(&m, ev))
            return 1;
        if (r == 0 && timeout_ms >= 0 && now_ms() >= end)
            return 0;
    }
}

// ---- Connection ---------------------------------------------------------

static void close_queues(void)
{
    if (conn.out >= 0)
        mq_close(conn.out);
    if (conn.in >= 0)
        mq_close(conn.in);
    free(conn.fifo);
    conn = (typeof(conn)){ .out = -1, .in = -1 };
}

// Wait for the WM's WELCOME on .in.
static int welcome(void)
{
    struct pollfd p = { .fd = conn.in, .events = POLLIN };
    int n = poll(&p, 1, CONNECT_MS);
    if (n < 0)
        return -1;
    if (n == 0)
        return fail(ETIMEDOUT);
    if (!(p.revents & POLLIN))
        return fail(ECONNREFUSED);
    uint8_t buf[WM_IN_MSGSIZE];
    ssize_t len = mq_receive(conn.in, (char *)buf, sizeof buf, NULL);
    wm_msg m;
    if (len < 0 || wm_unpack(buf, (size_t)len, &m) != 0 || m.type != WM_WELCOME)
        return fail(EPROTO);
    if (m.welcome.version != WM_PROTO_VERSION)
        return fail(EPROTO);
    conn.info = (wm_info){ m.welcome.width, m.welcome.height, m.welcome.max_windows };
    return 0;
}

int wm_connect(void)
{
    if (conn.connected)
        return fail(EISCONN);
    mqd_t hello = mq_open(WM_QUEUE, O_WRONLY);
    if (hello < 0)
        return -1;   // ENOENT: no WM

    char out_name[32], in_name[32];
    int pid = getpid();
    snprintf(out_name, sizeof out_name, WM_QUEUE_OUT, pid);
    snprintf(in_name, sizeof in_name, WM_QUEUE_IN, pid);
    struct mq_attr out_attr = { .mq_maxmsg = WM_OUT_MAXMSG, .mq_msgsize = WM_OUT_MSGSIZE };
    struct mq_attr in_attr = { .mq_maxmsg = WM_IN_MAXMSG, .mq_msgsize = WM_IN_MSGSIZE };
    conn.out = mq_open(out_name, O_CREAT | O_EXCL | O_WRONLY, 0600, &out_attr);
    if (conn.out >= 0)
        conn.in = mq_open(in_name, O_CREAT | O_EXCL | O_RDONLY | O_NONBLOCK, 0600, &in_attr);

    int err = 0;
    if (conn.out < 0 || conn.in < 0) {
        err = errno;
    } else {
        wm_msg m = { .type = WM_HELLO, .hello = { WM_PROTO_VERSION, (uint32_t)pid } };
        uint8_t buf[WM_HELLO_MSGSIZE];
        int n = wm_pack(&m, buf, sizeof buf);
        struct timespec t;
        deadline_in(&t, CONNECT_MS);
        if (mq_timedsend(hello, (const char *)buf, (size_t)n, 0, &t) < 0 || welcome() < 0)
            err = errno;
    }
    mq_close(hello);
    // The WM unlinks them too, once open; whoever is first wins.
    if (conn.out >= 0)
        mq_unlink(out_name);
    if (conn.in >= 0)
        mq_unlink(in_name);
    if (err != 0) {
        close_queues();
        return fail(err);
    }
    conn.connected = true;
    return 0;
}

void wm_disconnect(void)
{
    close_queues();
}

int wm_fd(void)
{
    return conn.connected ? conn.in : -1;
}

const wm_info *wm_screen(void)
{
    return conn.connected ? &conn.info : NULL;
}

// ---- Requests -------------------------------------------------------------

int wm_window_create(const wm_window_spec *spec)
{
    const char *title = spec->title != NULL ? spec->title : "";
    bool auto_place = spec->x == WM_PLACE_AUTO && spec->y == WM_PLACE_AUTO;
    if (strlen(title) > WM_TITLE_MAX || spec->w < 0 || spec->h < 0 || spec->w > 65535
        || spec->h > 65535 || (spec->w == 0) != (spec->h == 0) || spec->owner < 0
        || spec->owner > 65535
        || (!auto_place && (spec->x < -32767 || spec->x > 32767 || spec->y < -32767
                            || spec->y > 32767)))
        return fail(EINVAL);
    wm_msg m = { .type = WM_WINDOW_CREATE,
                 .create = { .r = { (int16_t)spec->x, (int16_t)spec->y,
                                    (uint16_t)spec->w, (uint16_t)spec->h },
                             .background = spec->background,
                             .flags = (uint8_t)((spec->motion ? WM_WINDOW_MOTION : 0)
                                                | (spec->popup ? WM_WINDOW_POPUP : 0)
                                                | (spec->fixed ? WM_WINDOW_FIXED : 0)
                                                | (spec->modal ? WM_WINDOW_MODAL : 0)
                                                | (spec->double_buffer ? WM_WINDOW_DOUBLE : 0)
                                                | (spec->frames ? WM_WINDOW_FRAMES : 0)),
                             .owner = (uint16_t)spec->owner } };
    strcpy(m.create.title, title);
    return request(&m);
}

static int check_id(int id)
{
    return id >= 0 && id <= 65535 ? 0 : fail(EINVAL);
}

int wm_window_destroy(int win)
{
    if (check_id(win) < 0)
        return -1;
    wm_msg m = { .type = WM_WINDOW_DESTROY, .id = (uint16_t)win };
    return post(&m);
}

int wm_window_configure(int win, int x, int y, int w, int h)
{
    if (check_id(win) < 0 || w <= 0 || h <= 0 || w > 65535 || h > 65535 || x < -32768
        || x > 32767 || y < -32768 || y > 32767)
        return fail(EINVAL);
    wm_msg m = { .type = WM_WINDOW_CONFIGURE, .id = (uint16_t)win,
                 .configure = { (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h } };
    return post(&m);
}

int wm_window_title(int win, const char *title)
{
    if (check_id(win) < 0 || strlen(title) > WM_TITLE_MAX)
        return fail(EINVAL);
    wm_msg m = { .type = WM_WINDOW_TITLE, .id = (uint16_t)win };
    strcpy(m.title, title);
    return post(&m);
}

int wm_window_motion(int win, bool on)
{
    if (check_id(win) < 0)
        return -1;
    wm_msg m = { .type = WM_WINDOW_MOTION_SET, .id = (uint16_t)win, .on = on };
    return post(&m);
}

int wm_window_state(uint16_t win, uint8_t state)
{
    wm_msg m = { .type = WM_WINDOW_STATE, .id = win, .state = state };
    return post(&m);
}

// Send data as one batch of DRAW or UPLOAD messages: a first message with
// the total length, then continuations.
static int send_chunks(uint8_t type, uint16_t id, uint16_t req, const uint8_t *data, size_t n)
{
    if (n > WM_BATCH_MAX)
        return fail(EMSGSIZE);
    size_t first = type == WM_DRAW ? WM_DRAW_FIRST_DATA : WM_UPLOAD_FIRST_DATA;
    size_t cont = type == WM_DRAW ? WM_DRAW_CONT_DATA : WM_UPLOAD_CONT_DATA;
    size_t sent = 0;
    bool is_first = true;
    do {
        size_t len = n - sent;
        size_t room = is_first ? first : cont;
        if (len > room)
            len = room;
        bool more = sent + len < n;
        wm_msg m = { .type = type, .id = id, .req = req,
                     .chunk = { .flags = (uint8_t)((more ? WM_CHUNK_MORE : 0)
                                                   | (is_first ? 0 : WM_CHUNK_CONT)),
                                .total = (uint32_t)n, .data = data + sent, .len = len } };
        if (send_msg(&m) < 0)
            return -1;
        sent += len;
        is_first = false;
    } while (sent < n);
    return 0;
}

int wm_draw(int win, const void *fc_bytes, size_t n)
{
    if (check_connected() < 0 || check_id(win) < 0)
        return -1;
    if (n == 0)
        return 0;
    return send_chunks(WM_DRAW, (uint16_t)win, 0, fc_bytes, n);
}

static int alloc_slot(uint8_t type)
{
    wm_msg m = { .type = type };
    return request(&m);
}

static int free_slot(uint8_t type, int slot)
{
    if (check_id(slot) < 0)
        return -1;
    wm_msg m = { .type = type, .id = (uint16_t)slot };
    return post(&m);
}

int wm_image_alloc(void)
{
    return alloc_slot(WM_IMAGE_ALLOC);
}

int wm_image_free(int slot)
{
    return free_slot(WM_IMAGE_FREE, slot);
}

int wm_font_alloc(void)
{
    return alloc_slot(WM_FONT_ALLOC);
}

int wm_font_free(int slot)
{
    return free_slot(WM_FONT_FREE, slot);
}

int wm_upload(int slot, const void *file, size_t n)
{
    if (check_connected() < 0 || check_id(slot) < 0)
        return -1;
    if (n == 0)
        return fail(EINVAL);
    uint16_t req = ++conn.req;
    if (send_chunks(WM_UPLOAD, (uint16_t)slot, req, file, n) < 0)
        return -1;
    int status = wait_reply(req, NULL);
    if (status < 0)
        return -1;
    return status > 0 ? fail(status) : 0;
}

int wm_menu_set(uint16_t win, const wm_menu_item *items, size_t n)
{
    if (check_connected() < 0)
        return -1;
    if (n > 65535)
        return fail(EMSGSIZE);
    static uint8_t bytes[WM_OUT_MSGSIZE];
    int len = wm_menu_encode(items, n, bytes, WM_OUT_MSGSIZE - 5);   // 5: the header
    if (len < 0)
        return fail(EMSGSIZE);
    wm_msg m = { .type = WM_MENU_SET, .id = win,
                 .menu_set = { .count = (uint16_t)n, .items = bytes, .len = (size_t)len } };
    return send_msg(&m);
}

int wm_menu_popup(uint16_t win, int x, int y, const wm_menu_item *items, size_t n)
{
    if (check_connected() < 0)
        return -1;
    if (n > 65535)
        return fail(EMSGSIZE);
    if (x < INT16_MIN || x > INT16_MAX || y < INT16_MIN || y > INT16_MAX)
        return fail(EINVAL);
    static uint8_t bytes[WM_OUT_MSGSIZE];
    int len = wm_menu_encode(items, n, bytes, WM_OUT_MSGSIZE - 9);   // 9: the header
    if (len < 0)
        return fail(EMSGSIZE);
    wm_msg m = { .type = WM_MENU_POPUP, .id = win,
                 .menu_popup = { .x = (int16_t)x, .y = (int16_t)y, .count = (uint16_t)n,
                                 .items = bytes, .len = (size_t)len } };
    return send_msg(&m);
}

int wm_theme_reload(void)
{
    wm_msg m = { .type = WM_THEME_RELOAD };
    return post(&m);
}

int wm_theme_get(uint8_t *colors, int max)
{
    if (colors == NULL && max > 0)
        return fail(EINVAL);
    conn.theme = colors;
    conn.theme_max = max > 0 ? max : 0;
    conn.theme_count = 0;
    wm_msg m = { .type = WM_THEME_GET };
    int r = request(&m);
    conn.theme_max = 0;
    return r < 0 ? -1 : conn.theme_count;
}

int wm_clip_set(uint8_t type, const void *data, size_t n)
{
    if (check_connected() < 0)
        return -1;
    if (n > WM_CLIP_MAX)
        return fail(EFBIG);
    if (data == NULL && n > 0)
        return fail(EINVAL);
    uint16_t req = ++conn.req;
    if (send_chunks(WM_CLIP_SET, type, req, data, n) < 0)
        return -1;
    int status = wait_reply(req, NULL);
    if (status < 0)
        return -1;
    return status > 0 ? fail(status) : 0;
}

void *wm_clip_get(uint8_t *type, size_t *n)
{
    if (check_connected() < 0)
        return NULL;
    uint16_t req = ++conn.req;
    wm_msg m = { .type = WM_CLIP_GET, .req = req };
    if (send_msg(&m) < 0)
        return NULL;
    conn.clip_on = true;
    conn.clip_bad = false;
    conn.clip_req = req;
    uint16_t value = 0;
    int status = wait_reply(req, &value);
    uint8_t *buf = conn.clip;
    size_t len = conn.clip_len;
    bool bad = conn.clip_bad;
    conn.clip_on = false;
    conn.clip = NULL;
    conn.clip_len = conn.clip_cap = 0;
    int err = status < 0 ? errno : status > 0 ? status : bad ? EPROTO : 0;
    if (err == 0 && buf == NULL && (buf = malloc(1)) == NULL)
        err = ENOMEM;
    if (err != 0) {
        free(buf);
        errno = err;
        return NULL;
    }
    buf[len] = '\0';
    if (type != NULL)
        *type = (uint8_t)value;
    if (n != NULL)
        *n = len;
    return buf;
}

int wm_shot(uint8_t what, wm_shot_sink sink, void *ctx)
{
    if (sink == NULL)
        return fail(EINVAL);
    if (check_connected() < 0)
        return -1;
    uint16_t req = ++conn.req;
    wm_msg m = { .type = WM_SHOT, .req = req, .shot_what = what };
    if (send_msg(&m) < 0)
        return -1;
    conn.shot_on = true;
    conn.shot_req = req;
    conn.shot_sink = sink;
    conn.shot_ctx = ctx;
    int status = wait_reply(req, NULL);
    conn.shot_on = false;
    if (status < 0)
        return -1;
    return status > 0 ? fail(status) : 0;
}

int wm_fullscreen(int win, bool on)
{
    if (check_id(win) < 0)
        return -1;
    wm_msg m = { .type = WM_FULLSCREEN, .id = (uint16_t)win, .on = on };
    return request(&m) < 0 ? -1 : 0;
}

int wm_sync(void)
{
    wm_msg m = { .type = WM_SYNC };
    return request(&m) < 0 ? -1 : 0;
}

int wm_list(wm_client_info *c, int nc, int *clients, wm_window_info *w, int nw, int *windows)
{
    conn.list_c = c;
    conn.list_w = w;
    conn.list_nc = c != NULL ? nc : 0;
    conn.list_nw = w != NULL ? nw : 0;
    conn.list_clients = conn.list_windows = 0;
    wm_msg m = { .type = WM_LIST };
    int r = request(&m);
    conn.list_nc = conn.list_nw = 0;
    if (r < 0)
        return -1;
    if (clients != NULL)
        *clients = conn.list_clients;
    if (windows != NULL)
        *windows = conn.list_windows;
    return 0;
}
