// Connections (wm.h): HELLO, each client's requests and drawing, sending
// to clients without ever blocking, and cleanup.
//
// The WM never waits on a client: what doesn't fit in a full .in waits in
// the client's backlog, and a client whose .in stays full for WM_HUNG_MS
// is disconnected. Mouse motion is merged while a client is behind
// (wm_route.h), so only real events can fill its queue.
#include "wm.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

client_t wm_clients[WM_CLIENTS_MAX];

static uint8_t image_owners[WM_IMAGE_SLOTS];
static uint8_t font_owners[WM_FONT_SLOTS];
wm_slots wm_images = { image_owners, 0, WM_IMAGE_SLOTS };
wm_slots wm_fonts = { font_owners, WM_FONT_FIRST, WM_FONT_SLOTS };

static uint32_t serials;
static uint8_t msg_buf[WM_OUT_MSGSIZE];

client_t *cli_by_serial(uint32_t serial)
{
    for (int i = 0; i < WM_CLIENTS_MAX; i++) {
        if (wm_clients[i].used && wm_clients[i].serial == serial)
            return &wm_clients[i];
    }
    return NULL;
}

static int in_fill(client_t *c)
{
    struct mq_attr a;
    return mq_getattr(c->in, &a) == 0 ? (int)a.mq_curmsgs : WM_IN_MAXMSG;
}

// ---- Sending ----------------------------------------------------------

// c can't be sent to any more. Its cleanup waits for clis_service: the
// sender's callers may still hold c's windows (a reply mid-WINDOW_CREATE,
// a state change walking a dialog chain).
static void doom(client_t *c, const char *why)
{
    if (c->doomed == NULL)
        c->doomed = why;
}

// Queue packed bytes for c, in order: straight into .in while it has room
// and nothing waits before them.
static void send_bytes(client_t *c, const uint8_t *buf, size_t n)
{
    if (!c->used || c->doomed != NULL)
        return;
    if (c->bl_count == 0) {
        if (mq_send(c->in, (const char *)buf, n, 0) == 0)
            return;
        if (errno != EAGAIN) {
            doom(c, "its queue failed");
            return;
        }
        c->full_since = wm_now_ms();
    }
    if (c->bl_count == WM_BACKLOG) {
        doom(c, "hung (its queue and backlog are full)");
        return;
    }
    int at = (c->bl_head + c->bl_count) % WM_BACKLOG;
    memcpy(c->backlog[at], buf, n);
    c->backlog_len[at] = (uint8_t)n;
    c->bl_count++;
}

static void send_packed(client_t *c, const wm_msg *m)
{
    uint8_t buf[WM_IN_MSGSIZE];
    int n = wm_pack(m, buf, sizeof buf);
    if (n < 0) {
        wm_log("can't pack %s for client %d", wm_msg_name(m->type), c->pid);
        return;
    }
    wm_debug("-> %d %s id %u", c->pid, wm_msg_name(m->type), m->id);
    send_bytes(c, buf, (size_t)n);
}

static void send_card(client_t *c, const FcEvent *ev)
{
    uint8_t raw[FC_EVENT_MAX_SIZE];
    int n = wm_card_encode(ev, raw);
    if (n < 0)
        return;
    wm_msg m = { .type = WM_CARD_EVENT, .id = ev->window, .card = { raw, (size_t)n } };
    send_packed(c, &m);
}

// The held motion goes out before anything else for c, so order is kept.
static void flush_motion(client_t *c)
{
    FcEvent ev;
    if (wm_motion_take(&c->motion, &ev))
        send_card(c, &ev);
}

void cli_send(client_t *c, const wm_msg *m)
{
    if (c == NULL || !c->used)
        return;
    flush_motion(c);
    send_packed(c, m);
}

void cli_card_event(client_t *c, const FcEvent *ev)
{
    if (c == NULL || !c->used)
        return;
    flush_motion(c);
    send_card(c, ev);
}

void cli_motion(client_t *c, const FcEvent *ev)
{
    if (c == NULL || !c->used)
        return;
    if (wm_motion_offer(&c->motion, ev, in_fill(c) + c->bl_count))
        send_card(c, ev);
}

static void reply(client_t *c, uint16_t req, int status, int value)
{
    wm_msg m = { .type = WM_REPLY, .req = req,
                 .reply = { .status = (int16_t)status, .value = (uint16_t)value } };
    cli_send(c, &m);
}

// WELCOME's or SCREEN's message: the screen's size and the most windows a
// program may open, as win_create counts them: the card's, less the root and
// the bar, the two menus and the dialog the WM keeps room for.
static wm_msg screen_msg(wm_msg_type type, uint8_t version)
{
    int max = wm_screen_now.max_windows - 1 - WM_OWN_WINDOWS;
    return (wm_msg){ .type = type,
                     .welcome = { version, wm_screen_now.width, wm_screen_now.height,
                                  (uint8_t)(max > 0 ? max : 0) } };
}

static void error(client_t *c, int err, uint8_t type, uint16_t id)
{
    c->dropped++;
    wm_log("client %d: %s %u refused: %s", c->pid, wm_msg_name(type), id, strerror(err));
    wm_msg m = { .type = WM_ERROR, .id = id, .error = { .err = (int16_t)err, .msg_type = type } };
    cli_send(c, &m);
}

// ---- The clipboard's stream ---------------------------------------------

// A CLIP_GET's answer goes on while c's .in has room and nothing waits in
// its backlog: CLIP_DATA messages, then the REPLY. Returns false when .in
// filled up first (the rest waits for the next round).
static bool clip_pump(client_t *c)
{
    if (c->doomed != NULL)
        return false;
    if (!c->clip_out.active || c->bl_count > 0)
        return c->bl_count == 0;
    clip_buf *b = c->clip_out.buf;
    uint32_t len = b != NULL ? b->len : 0;
    while (c->clip_out.offset < len) {
        uint32_t n = len - c->clip_out.offset;
        if (n > WM_CLIP_DATA_MAX)
            n = WM_CLIP_DATA_MAX;
        wm_msg m = { .type = WM_CLIP_DATA, .req = c->clip_out.req,
                     .clip_data = { b->bytes + c->clip_out.offset, n } };
        uint8_t buf[WM_IN_MSGSIZE];
        int k = wm_pack(&m, buf, sizeof buf);
        if (mq_send(c->in, (const char *)buf, (size_t)k, 0) != 0) {
            if (errno != EAGAIN) {
                doom(c, "its queue failed");
                return false;
            }
            if (c->full_since == 0)
                c->full_since = wm_now_ms();
            return false;
        }
        c->full_since = 0;   // it reads: the hung timer starts again when .in fills
        c->clip_out.offset += n;
    }
    uint16_t req = c->clip_out.req;
    uint8_t type = b != NULL ? b->type : WM_CLIP_TEXT;
    wm_debug("client %d: clipboard sent (%u bytes)", c->pid, (unsigned)len);
    clip_drop(b);
    c->clip_out.active = false;
    c->clip_out.buf = NULL;
    reply(c, req, 0, type);
    return true;
}

// ---- Screenshots (task 12.3b) ---------------------------------------------

// One shot at a time, for any client. The card is asked for the next chunk
// only when the client's .in has room for all of it, so a slow reader slows
// the shot down instead of filling its backlog. A client that goes away
// mid-shot doesn't stop it: the chunks are still asked for (and dropped)
// up to the last, so the card's capture ends cleanly.
static wm_shot_state shot;

static void shot_ask(void)
{
    wm_cmd cmd = { 0 };
    WM_CMD(cmd, fc_screenshot_next);
    wm_cmd_flush(&cmd);
    wm_shot_asked(&shot, wm_now_ms());
}

// Ask for the next chunk when its client has room for it; end an overdue shot.
static void shot_pump(void)
{
    if (!shot.active)
        return;
    client_t *c = cli_by_serial(shot.client);
    if (wm_shot_overdue(&shot, wm_now_ms())) {
        wm_log("screenshot: the card sent no chunk for %d ms (%u bytes so far)", WM_SHOT_WAIT_MS,
               (unsigned)shot.bytes);
        if (c != NULL)
            reply(c, shot.req, EIO, 0);
        return;
    }
    if (shot.asked)
        return;
    if (c == NULL || (c->bl_count == 0 && in_fill(c) <= WM_IN_MAXMSG - WM_SHOT_PIECES))
        shot_ask();
}

bool cli_shot_running(void)
{
    return shot.active;
}

static void shot_request(client_t *c, const wm_msg *m)
{
    if (wm_card_lent()) {
        wm_debug("client %d: SHOT refused: the card is lent", c->pid);
        reply(c, m->req, EBUSY, 0);
        return;
    }
    win_t *f = win_focused();
    wm_rect r;
    int err = wm_shot_begin(&shot, m->shot_what, wm_card_protocol(), f != NULL ? &f->outer : NULL,
                            c->serial, m->req, &r);
    if (err != 0) {
        wm_debug("client %d: SHOT %u refused: %s", c->pid, m->shot_what, strerror(err));
        reply(c, m->req, err, 0);
        return;
    }
    wm_debug("client %d: SHOT %u at %d,%d %ux%u", c->pid, m->shot_what, r.x, r.y, r.w, r.h);
    wm_cmd cmd = { 0 };
    WM_CMD(cmd, fc_screenshot_start, (uint16_t)r.x, (uint16_t)r.y, r.w, r.h);
    wm_cmd_flush(&cmd);
    shot_pump();
}

void cli_shot_chunk(const FcScreenshotChunk *chunk)
{
    uint32_t serial = shot.client;
    uint16_t req = shot.req;
    int status;
    if (!wm_shot_chunk(&shot, chunk, &status)) {
        wm_debug("screenshot: a chunk nobody waits for dropped");
        return;
    }
    client_t *c = cli_by_serial(serial);
    for (size_t at = 0; c != NULL && at < chunk->length; at += WM_SHOT_DATA_MAX) {
        size_t n = chunk->length - at;
        if (n > WM_SHOT_DATA_MAX)
            n = WM_SHOT_DATA_MAX;
        wm_msg m = { .type = WM_SHOT_DATA, .req = req, .shot_data = { chunk->data + at, n } };
        cli_send(c, &m);
    }
    if (status < 0) {
        shot_pump();
        return;
    }
    wm_debug("screenshot: done, %u bytes (%s)", (unsigned)shot.bytes, status == 0 ? "ok" : "no picture");
    if (c != NULL)
        reply(c, req, status, 0);
}

// CLIP_GET: the answer starts at once; one at a time per client.
static void clip_get(client_t *c, uint16_t req)
{
    if (c->clip_out.active) {
        reply(c, req, EBUSY, 0);
        return;
    }
    clip_buf *b = clip_take();
    c->clip_out.active = true;
    c->clip_out.buf = b;
    c->clip_out.offset = 0;
    c->clip_out.req = req;
    wm_debug("client %d: CLIP_GET (%u bytes)", c->pid, b != NULL ? (unsigned)b->len : 0u);
    clip_pump(c);
}

// A whole CLIP_SET batch: the clipboard replaced, or the reason not.
static void clip_done(client_t *c)
{
    wm_batch *b = &c->batch;
    uint16_t req = b->req, type = b->id;
    uint32_t len = b->total;
    int status = clip_set(type, b->buf + WM_BATCH_HEADROOM, len);
    if (status != 0)
        wm_log("client %d: CLIP_SET of %u bytes refused: %s", c->pid, (unsigned)len,
               strerror(status));
    else
        wm_debug("client %d: clipboard set (type %u, %u bytes)", c->pid, (unsigned)type,
                 (unsigned)len);
    wm_batch_clear(b);
    reply(c, req, status, 0);
}

// CLIP_SET's first message: an empty clipboard (total 0) and the size limit
// are settled here; true when the batch goes on to wm_batch_feed.
static bool clip_first(client_t *c, const wm_msg *m)
{
    if (m->chunk.total == 0 && m->chunk.len == 0 && !(m->chunk.flags & WM_CHUNK_MORE)) {
        if (wm_batch_discard(&c->batch))
            wm_log("client %d: unfinished batch discarded", c->pid);
        int status = clip_set(m->id, NULL, 0);
        wm_debug("client %d: clipboard cleared", c->pid);
        reply(c, m->req, status, 0);
        return false;
    }
    if (m->chunk.total > WM_CLIP_MAX) {
        if (wm_batch_discard(&c->batch))
            wm_log("client %d: unfinished batch discarded", c->pid);
        wm_batch_refuse(&c->batch, m);
        wm_log("client %d: CLIP_SET of %u bytes refused: %s", c->pid,
               (unsigned)m->chunk.total, strerror(EFBIG));
        reply(c, m->req, EFBIG, 0);
        return false;
    }
    return true;
}

// ---- Ending a hung client (task 18.5.3) -----------------------------------
// A client dropped as hung loses its windows but would keep running, and then
// only Settings > Processes could end it. It gets SIGTERM, and SIGKILL if it
// is still there WM_KILL_MS later (kill(pid, 0) finds it gone).

#define WM_KILL_MS 2000
#define WM_KILLS_MAX 8
static struct { pid_t pid; long at; } kills[WM_KILLS_MAX];

static void end_hung(pid_t pid)
{
    if (pid <= 1)
        return;
    wm_log("client %d: SIGTERM (hung)", pid);
    kill(pid, SIGTERM);
    for (int i = 0; i < WM_KILLS_MAX; i++) {
        if (kills[i].pid == 0) {
            kills[i].pid = pid;
            kills[i].at = wm_now_ms() + WM_KILL_MS;
            return;
        }
    }
    wm_log("client %d: too many kills pending, SIGKILL now", pid);
    kill(pid, SIGKILL);
}

static void kills_service(long now)
{
    for (int i = 0; i < WM_KILLS_MAX; i++) {
        if (kills[i].pid == 0 || now < kills[i].at)
            continue;
        if (kill(kills[i].pid, 0) == 0) {
            wm_log("client %d: still there, SIGKILL", kills[i].pid);
            kill(kills[i].pid, SIGKILL);
        }
        kills[i].pid = 0;
    }
}

// ---- Service ------------------------------------------------------------

// Disconnect c; a hung one is also ended.
static void drop(client_t *c, const char *why)
{
    pid_t pid = c->pid;
    bool hung = strncmp(why, "hung", 4) == 0;
    cli_disconnect(c, why);
    if (hung)
        end_hung(pid);
}

void clis_service(void)
{
    long now = wm_now_ms();
    kills_service(now);
    for (int i = 0; i < WM_CLIENTS_MAX; i++) {
        client_t *c = &wm_clients[i];
        if (!c->used)
            continue;
        if (c->doomed != NULL) {
            drop(c, c->doomed);
            continue;
        }
        while (c->bl_count > 0) {
            int at = c->bl_head;
            if (mq_send(c->in, (const char *)c->backlog[at], c->backlog_len[at], 0) != 0)
                break;
            c->bl_head = (c->bl_head + 1) % WM_BACKLOG;
            c->bl_count--;
        }
        bool clip_flowing = clip_pump(c);
        if (c->doomed != NULL) {
            drop(c, c->doomed);
            continue;
        }
        if (c->bl_count == 0 && clip_flowing)
            c->full_since = 0;
        if (c->full_since != 0 && now - c->full_since > WM_HUNG_MS) {
            drop(c, "hung (its queue stayed full for 2 s)");
            continue;
        }
        if (c->motion.held && c->bl_count == 0 && in_fill(c) < WM_MERGE_AT)
            flush_motion(c);
    }
    shot_pump();
}

int clis_timeout(void)
{
    long now = wm_now_ms();
    int t = -1;
    for (int i = 0; i < WM_KILLS_MAX; i++) {
        if (kills[i].pid != 0) {
            long l = kills[i].at - now;
            int left = l > 0 ? (int)l : 0;
            if (t < 0 || left < t)
                t = left;
        }
    }
    for (int i = 0; i < WM_CLIENTS_MAX; i++) {
        client_t *c = &wm_clients[i];
        if (!c->used)
            continue;
        int left = -1;
        if (c->full_since != 0) {
            long l = c->full_since + WM_HUNG_MS + 1 - now;
            left = l > 0 ? (int)l : 0;
        }
        if (c->motion.held || c->bl_count > 0)
            left = left < 0 || left > 50 ? 50 : left;   // room comes back without a wake
        if (c->clip_out.active)   // a clipboard stream: 64 KB is ~1100 messages
            left = left < 0 || left > 10 ? 10 : left;
        if (left >= 0 && (t < 0 || left < t))
            t = left;
    }
    if (shot.active) {   // room for the next chunk, or the card's deadline
        long l = shot.asked ? shot.asked_at + WM_SHOT_WAIT_MS - now : 10;
        int left = l > 0 ? (int)l : 0;
        if (t < 0 || left < t)
            t = left;
    }
    return t;
}

// ---- Connections ----------------------------------------------------------

void cli_hello(const wm_msg *m)
{
    int pid = (int)m->hello.pid;
    char out_name[32], in_name[32];
    snprintf(out_name, sizeof out_name, WM_QUEUE_OUT, pid);
    snprintf(in_name, sizeof in_name, WM_QUEUE_IN, pid);
    mqd_t out = mq_open(out_name, O_RDONLY | O_NONBLOCK);
    mqd_t in = mq_open(in_name, O_WRONLY | O_NONBLOCK);
    // Unlinked at once: from now on a close by either side is a POLLHUP.
    mq_unlink(out_name);
    mq_unlink(in_name);
    if (out < 0 || in < 0) {
        wm_log("HELLO from %d: its queues are gone", pid);
        if (out >= 0)
            mq_close(out);
        if (in >= 0)
            mq_close(in);
        return;
    }

    wm_msg w = screen_msg(WM_WELCOME, WM_PROTO_VERSION);
    uint8_t buf[WM_IN_MSGSIZE];
    int n = wm_pack(&w, buf, sizeof buf);
    client_t *c = NULL;
    for (int i = 0; i < WM_CLIENTS_MAX && c == NULL; i++) {
        if (!wm_clients[i].used)
            c = &wm_clients[i];
    }
    const char *refused = m->hello.version != WM_PROTO_VERSION ? "another protocol version"
                        : c == NULL ? "no room for more clients"
                        : NULL;
    if (refused == NULL || m->hello.version != WM_PROTO_VERSION)
        mq_send(in, (const char *)buf, (size_t)n, 0);   // a mismatch learns the WM's version
    if (refused != NULL) {
        wm_log("client %d refused: %s", pid, refused);
        mq_close(out);
        mq_close(in);
        return;
    }
    *c = (client_t){ .used = true, .num = (uint8_t)(c - wm_clients + 1), .pid = pid,
                     .out = out, .in = in, .serial = ++serials };
    wm_log("client %d connected", pid);
}

void cli_disconnect(client_t *c, const char *why)
{
    if (!c->used)
        return;
    wm_log("client %d gone: %s", c->pid, why);
    wm_lend_client_gone(c);   // its windows' cleanup then goes nowhere: recover() redraws
    c->used = false;   // first: nothing more is sent to it meanwhile
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        if (wm_windows[i].used && wm_windows[i].owner == c)
            win_destroy(&wm_windows[i]);
    }
    wm_cmd cmd = { 0 };
    for (int s = 0; s < WM_IMAGE_SLOTS; s++) {
        if (wm_slot_owner(&wm_images, s) == c->num) {
            wm_slot_free(&wm_images, s, c->num);
            WM_CMD(cmd, fc_delete_image, (uint16_t)s);
            if (cmd.n > sizeof cmd.b - 8)
                wm_cmd_flush(&cmd);
        }
    }
    for (int s = WM_FONT_FIRST; s < WM_FONT_FIRST + WM_FONT_SLOTS; s++) {
        if (wm_slot_owner(&wm_fonts, s) == c->num) {
            wm_slot_free(&wm_fonts, s, c->num);
            WM_CMD(cmd, fc_delete_font, (uint16_t)s);
            if (cmd.n > sizeof cmd.b - 8)
                wm_cmd_flush(&cmd);
        }
    }
    wm_cmd_flush(&cmd);
    if (wm_batch_discard(&c->batch))
        wm_log("client %d: its unfinished batch discarded", c->pid);
    clip_drop(c->clip_out.buf);
    mq_close(c->out);
    mq_close(c->in);
    *c = (client_t){ 0 };
}

void clis_disconnect_all(const char *why)
{
    for (int i = 0; i < WM_CLIENTS_MAX; i++)
        cli_disconnect(&wm_clients[i], why);
}

void clis_lost(void)
{
    wm_msg m = { .type = WM_LOST };
    for (int i = 0; i < WM_CLIENTS_MAX; i++)
        cli_send(&wm_clients[i], &m);
}

void clis_screen_changed(void)
{
    wm_msg m = screen_msg(WM_SCREEN, 0);
    for (int i = 0; i < WM_CLIENTS_MAX; i++)
        cli_send(&wm_clients[i], &m);
}

void clis_theme_changed(void)
{
    wm_msg m = { .type = WM_THEME_CHANGED };
    for (int i = 0; i < WM_CLIENTS_MAX; i++)
        cli_send(&wm_clients[i], &m);
}

// ---- Requests ---------------------------------------------------------

// c's window id, or NULL after an ERROR (unknown: EINVAL; another's: EPERM).
static win_t *own_window(client_t *c, const wm_msg *m)
{
    win_t *w = win_find(m->id);
    if (w == NULL || w->owner != c) {
        error(c, w == NULL ? EINVAL : EPERM, m->type, m->id);
        return NULL;
    }
    return w;
}

static void draw_done(client_t *c)
{
    wm_batch *b = &c->batch;
    win_t *w = win_find(b->id);
    if (w == NULL || w->owner != c) {
        error(c, w == NULL ? EINVAL : EPERM, WM_DRAW, b->id);   // destroyed meanwhile
    } else if (w->state == WM_STATE_MINIMIZED) {
        c->dropped++;   // accepted, not drawn: the restore's Exposes redraw it
        wm_debug("client %d: DRAW to minimized window %u dropped", c->pid, w->id);
    } else {
        // set target + the batch, in one write: nothing comes between them.
        uint8_t *start = b->buf + WM_BATCH_HEADROOM - 4;
        fc_set_target(start, 4, b->id, FC_PART_CLIENT);
        wm_card_write(start, 4 + b->total);
    }
    wm_batch_clear(b);
}

// The slot table a file is for, from its magic ("FB" image, "FF" font).
static wm_slots *upload_kind(const wm_batch *b, bool *font)
{
    const uint8_t *f = b->buf + WM_BATCH_HEADROOM;
    if (b->total < 2 || f[0] != 'F' || (f[1] != 'B' && f[1] != 'F'))
        return NULL;
    *font = f[1] == 'F';
    return *font ? &wm_fonts : &wm_images;
}

static void upload_done(client_t *c)
{
    wm_batch *b = &c->batch;
    uint16_t slot = b->id, req = b->req;
    uint32_t serial = c->serial;
    bool font = false;
    wm_slots *s = upload_kind(b, &font);
    int owner = s != NULL ? wm_slot_owner(s, slot) : -1;
    int status = s == NULL || owner <= 0 ? EINVAL : owner != c->num ? EPERM : 0;
    if (status == 0) {
        wm_cmd cmd = { 0 };
        WM_CMD(cmd, font ? fc_delete_font : fc_delete_image, slot);   // the slot's old file
        wm_cmd_flush(&cmd);
        // Lent (full screen): accepted, its write dropped; LOST makes the
        // client upload it again.
        long largest = wm_card_lent() ? (long)b->total : wm_card_largest_free();   // handles events meanwhile
        if (cli_by_serial(serial) != c)
            return;   // gone meanwhile (cleanup freed the batch)
        if (largest < 0) {
            status = EIO;
        } else if (b->total > (uint32_t)largest) {
            status = ENOMEM;
        } else {
            uint8_t *h = b->buf + WM_BATCH_HEADROOM - 7;
            h[0] = font ? 0x11 : 0x10;
            h[1] = (uint8_t)slot;
            h[2] = (uint8_t)(slot >> 8);
            for (int i = 0; i < 4; i++)
                h[3 + i] = (uint8_t)(b->total >> (8 * i));
            if (wm_card_write(h, 7 + b->total) < 0)
                status = EIO;
        }
    }
    if (status != 0)
        wm_log("client %d: upload to slot %u failed: %s", c->pid, slot, strerror(status));
    wm_batch_clear(b);
    reply(c, req, status, slot);
}

static void chunk(client_t *c, const wm_msg *m)
{
    bool first = !(m->chunk.flags & WM_CHUNK_CONT);
    if (first && m->type == WM_CLIP_SET && !clip_first(c, m))
        return;
    if (first && m->type == WM_DRAW) {
        win_t *w = win_find(m->id);
        if (w == NULL || w->owner != c) {
            if (wm_batch_discard(&c->batch))
                wm_log("client %d: unfinished batch discarded", c->pid);
            wm_batch_refuse(&c->batch, m);
            error(c, w == NULL ? EINVAL : EPERM, m->type, m->id);
            return;
        }
    }
    bool discarded;
    int r = wm_batch_feed(&c->batch, m, &discarded);
    if (discarded)
        wm_log("client %d: unfinished batch discarded (a new one began)", c->pid);
    if (r < 0) {
        if (m->type != WM_DRAW && first)
            reply(c, m->req, -r, m->type == WM_UPLOAD ? m->id : 0);
        else
            error(c, -r, m->type, m->id);
        return;
    }
    if (r == WM_BATCH_SKIPPED) {
        c->dropped++;
        return;
    }
    if (r == WM_BATCH_DONE && m->type == WM_DRAW)
        draw_done(c);
    else if (r == WM_BATCH_DONE && m->type == WM_UPLOAD)
        upload_done(c);
    else if (r == WM_BATCH_DONE)
        clip_done(c);
}

static uint8_t list_flags(const win_t *w)
{
    return (uint8_t)((w->popup ? WM_LIST_POPUP : 0) | (w->id == wm_focus ? WM_LIST_FOCUSED : 0)
                     | (w->motion ? WM_LIST_MOTION : 0) | (w->menu != NULL ? WM_LIST_MENUS : 0)
                     | (w->state == WM_STATE_MINIMIZED ? WM_LIST_MINIMIZED : 0)
                     | (w->state == WM_STATE_MAXIMIZED ? WM_LIST_MAXIMIZED : 0)
                     | (w->fixed ? WM_LIST_FIXED : 0) | (w->modal ? WM_LIST_MODAL : 0));
}

static void list(client_t *c, uint16_t req)
{
    int items = 0;
    for (int i = 0; i < WM_CLIENTS_MAX; i++) {
        client_t *o = &wm_clients[i];
        if (!o->used)
            continue;
        wm_msg m = { .type = WM_LIST_CLIENT,
                     .list_client = { .pid = (uint32_t)o->pid,
                                      .windows = (uint8_t)win_count(o),
                                      .images = (uint16_t)wm_slot_count(&wm_images, o->num),
                                      .fonts = (uint8_t)wm_slot_count(&wm_fonts, o->num),
                                      .in_fill = (uint8_t)in_fill(o),
                                      .merged = o->motion.merged, .dropped = o->dropped } };
        cli_send(c, &m);
        items++;
    }
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *w = &wm_windows[i];
        if (!w->used)
            continue;
        wm_msg m = { .type = WM_LIST_WINDOW, .id = w->id,
                     .list_window = { .owner = (uint32_t)w->owner->pid, .r = win_client(w),
                                      .flags = list_flags(w), .owner_window = w->owner_id } };
        // The title cut to fit, at a character's start.
        size_t len = strlen(w->title);
        if (len > WM_LIST_TITLE_MAX) {
            len = WM_LIST_TITLE_MAX;
            while (len > 0 && (w->title[len] & 0xC0) == 0x80)
                len--;
        }
        memcpy(m.list_window.title, w->title, len);
        m.list_window.title[len] = '\0';
        cli_send(c, &m);
        items++;
    }
    reply(c, req, 0, items);
}

// MENU_SET: the window's menus replaced (or removed), or an ERROR and a log
// line naming the rule.
static void menu_set(client_t *c, const wm_msg *m)
{
    win_t *w = own_window(c, m);
    if (w == NULL)
        return;
    char why[96];
    wm_menu *menu = NULL;
    int r = w->popup ? (snprintf(why, sizeof why, "a popup has no menus"), -EINVAL)
                     : wm_menu_parse(m->menu_set.items, m->menu_set.len, m->menu_set.count,
                                     &menu, why, sizeof why);
    if (r == -ENOMEM)
        snprintf(why, sizeof why, "out of memory");
    if (r < 0) {
        wm_log("MENU_SET window %u %s", w->id, why);
        error(c, -r, m->type, m->id);
        return;
    }
    bar_menus_changing(w);
    wm_menu_free(w->menu);
    w->menu = menu;
    bar_menus_changed(w);
}

// MENU_POPUP: the window's popup menu opened at its point, or an ERROR and a
// log line naming the rule.
static void menu_popup(client_t *c, const wm_msg *m)
{
    win_t *w = own_window(c, m);
    if (w == NULL)
        return;
    char why[96];
    wm_menu *menu = NULL;
    int r = w->state == WM_STATE_MINIMIZED
                ? (snprintf(why, sizeof why, "minimized"), -EINVAL)
            : win_blocked(w)   // a dialog over it: the menu couldn't be used
                ? (snprintf(why, sizeof why, "blocked by a modal dialog"), -EINVAL)
                : wm_menu_popup_parse(m->menu_popup.items, m->menu_popup.len,
                                      m->menu_popup.count, &menu, why, sizeof why);
    if (r == -ENOMEM)
        snprintf(why, sizeof why, "out of memory");
    if (r < 0) {
        wm_log("MENU_POPUP window %u %s", w->id, why);
        error(c, -r, m->type, m->id);
        return;
    }
    wm_rect at = win_client(w);
    pmenu_open(w, menu, at.x + m->menu_popup.x, at.y + m->menu_popup.y);
}

static void handle(client_t *c, const wm_msg *m)
{
    if (m->type != WM_DRAW && m->type != WM_UPLOAD && m->type != WM_CLIP_SET
        && wm_batch_discard(&c->batch))
        wm_log("client %d: unfinished batch discarded (%s came)", c->pid, wm_msg_name(m->type));
    win_t *w;
    int r;
    switch (m->type) {
    case WM_WINDOW_CREATE:
        r = win_create(c, m);
        reply(c, m->req, r < 0 ? -r : 0, r < 0 ? 0 : r);
        if (r > 0)
            win_announce(win_find((uint16_t)r));
        break;
    case WM_WINDOW_DESTROY:
        if ((w = own_window(c, m)) != NULL)
            win_destroy(w);
        break;
    case WM_WINDOW_CONFIGURE:
        if ((w = own_window(c, m)) != NULL) {
            // The frame around it must fit the card's 16-bit size too.
            const FcInsets *in = &w->insets;
            if (m->configure.w == 0 || m->configure.h == 0
                || (long)m->configure.w + in->left + in->right > 65535
                || (long)m->configure.h + in->top + in->bottom > 65535)
                error(c, EINVAL, m->type, m->id);
            else
                win_configure(w, m->configure);
        }
        break;
    case WM_WINDOW_TITLE:
        if ((w = own_window(c, m)) != NULL)
            win_set_title(w, m->title);
        break;
    case WM_WINDOW_MOTION_SET:
        if ((w = own_window(c, m)) != NULL)
            win_set_motion(w, m->on);
        break;
    case WM_MENU_SET:
        menu_set(c, m);
        break;
    case WM_MENU_POPUP:
        menu_popup(c, m);
        break;
    case WM_WINDOW_STATE:
        if ((w = own_window(c, m)) == NULL)
            break;
        // An owned dialog's state follows its owner's.
        if (w->popup || w->owner_id != 0 || m->state > WM_STATE_MAXIMIZED
            || (m->state == WM_STATE_MAXIMIZED && w->fixed))
            error(c, EINVAL, m->type, m->id);
        else
            win_request_state(w, m->state);
        break;
    case WM_THEME_RELOAD:
        wm_theme_reload_now();
        break;
    case WM_DRAW:
    case WM_UPLOAD:
    case WM_CLIP_SET:
        chunk(c, m);
        break;
    case WM_CLIP_GET:
        clip_get(c, m->req);
        break;
    case WM_SHOT:
        shot_request(c, m);
        break;
    case WM_FULLSCREEN:
        reply(c, m->req, wm_fullscreen_request(c, m->id, m->on), 0);
        break;
    case WM_IMAGE_ALLOC:
    case WM_FONT_ALLOC:
        r = wm_slot_alloc(m->type == WM_IMAGE_ALLOC ? &wm_images : &wm_fonts, c->num);
        reply(c, m->req, r < 0 ? -r : 0, r < 0 ? 0 : r);
        break;
    case WM_IMAGE_FREE:
    case WM_FONT_FREE: {
        bool image = m->type == WM_IMAGE_FREE;
        r = wm_slot_free(image ? &wm_images : &wm_fonts, m->id, c->num);
        if (r < 0) {
            error(c, -r, m->type, m->id);
            break;
        }
        wm_cmd cmd = { 0 };
        WM_CMD(cmd, image ? fc_delete_image : fc_delete_font, m->id);
        wm_cmd_flush(&cmd);
        break;
    }
    case WM_SYNC:
        wm_sync_request(c, m->req);
        break;
    case WM_LIST:
        list(c, m->req);
        break;
    case WM_THEME_GET: {
        wm_msg t = { .type = WM_THEME };
        t.theme.count = (uint8_t)wm_theme_colors(&wm_theme_now, t.theme.colors,
                                                 WM_THEME_COLORS_MAX);
        cli_send(c, &t);
        reply(c, m->req, 0, t.theme.count);
        break;
    }
    default:
        error(c, EINVAL, m->type, m->id);
        break;
    }
}

bool cli_receive(client_t *c)
{
    ssize_t n = mq_receive(c->out, (char *)msg_buf, sizeof msg_buf, NULL);
    if (n < 0) {
        if (errno == EAGAIN)
            return true;
        cli_disconnect(c, "its queue failed");
        return false;
    }
    wm_msg m;
    if (wm_unpack(msg_buf, (size_t)n, &m) != 0) {
        error(c, EINVAL, msg_buf[0], 0);
        return c->used && c->doomed == NULL;
    }
    wm_debug("<- %d %s id %u req %u", c->pid, wm_msg_name(m.type), m.id, m.req);
    handle(c, &m);
    return c->used && c->doomed == NULL;
}
