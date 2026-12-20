// The game library's full-screen backend (task 9.17e, game_backend.h): the
// card at 320x240 with a double buffer, driven through the game's own gpu fd.
// It owns every image slot, writes the frame's bytes as they are and ends
// each frame with a swap; the card's "frame shown" events pace the loop.
// The same code runs on the host tests, which supply ace_gpu_open.
#include "game_backend.h"

#include <ace/gpu.h>
#include <errno.h>
#include <fortuna_client.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SLOTS 1024              // the card's image slots (fc_upload_image: 0-1023)
#define INFO_WAIT_MS 1000

static int fd = -1;
static FcParser parser;
static uint8_t slot_used[SLOTS / 8];
static uint8_t rbuf[256];       // bytes read, not parsed yet
static size_t rpos, rlen;
static bool pointer_hidden = true;  // hidden while the card is ours unless game_pointer(true)

// Frame statistics for GAME_STATS (16.63): printed at close, to tell lost
// "frame shown" events (the card or the link) from late ones (the pacing).
#define SWAP_RING 16
static struct {
    unsigned swaps, events, orphans;        // orphans: an event with no swap waiting
    unsigned vsync_step[4];                 // VSyncs between events: 1, 2, 3, 4+ (0 counts as 1)
    bool have_vsync;
    uint16_t last_vsync;
    int64_t sent[SWAP_RING];                // send times of swaps with no event yet
    unsigned head, count, dropped;          // dropped: swaps pushed out of a full ring
    int64_t lat_sum_us, lat_max_us;
    unsigned lat_n;
} st;

static int64_t now_us(void)
{
    return gb_now_us();
}

static int write_all(const uint8_t *p, size_t n)
{
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

// Send one command built by an fc_* call; n is its result.
static int send_cmd(const uint8_t *buf, int n)
{
    if (n < 0) {
        errno = EMSGSIZE;
        return -1;
    }
    return write_all(buf, (size_t)n);
}

static int send_mode(void)
{
    uint8_t b[16];
    if (send_cmd(b, fc_mode_switch(b, sizeof b, FC_MODE_DOUBLE, FC_RESOLUTION_320X240)) < 0)
        return -1;
    return send_cmd(b, fc_frame_events(b, sizeof b, 0, true));
}

static bool is_320x240_double(const FcInfo *i)
{
    return i->mode == FC_MODE_DOUBLE && i->resolution == FC_RESOLUTION_320X240;
}

// Read what is waiting (waiting up to timeout_ms for the first bytes; -1
// forever) into rbuf: 1, 0 on timeout, -1/errno.
static int fill(int64_t timeout_ms)
{
    struct pollfd p = { .fd = fd, .events = POLLIN };
    int r;
    do {
        r = poll(&p, 1, (int)timeout_ms);
    } while (r < 0 && errno == EINTR);
    if (r <= 0)
        return r;
    ssize_t n = read(fd, rbuf, sizeof rbuf);
    if (n <= 0) {
        if (n == 0)
            errno = EPIPE;
        return -1;
    }
    rpos = 0;
    rlen = (size_t)n;
    return 1;
}

// The next complete card event from the fd: 1, 0 on timeout, -1/errno.
static int next_card_event(FcEvent *out, int timeout_ms)
{
    int64_t end = timeout_ms < 0 ? 0 : now_us() + (int64_t)timeout_ms * 1000;
    for (;;) {
        while (rpos < rlen) {
            if (fc_parser_feed(&parser, rbuf[rpos++], out))
                return 1;
        }
        int64_t left = -1;
        if (timeout_ms >= 0) {
            left = (end - now_us() + 999) / 1000;
            if (left < 0)
                left = 0;
        }
        int r = fill(left);
        if (r <= 0)
            return r;
    }
}

// An info query and its answer (other events meanwhile are dropped): 0, or
// -1/ETIMEDOUT.
static int query_info(FcInfo *info)
{
    uint8_t b[4];
    if (send_cmd(b, fc_info(b, sizeof b)) < 0)
        return -1;
    int64_t end = now_us() + INFO_WAIT_MS * 1000;
    for (;;) {
        int64_t left = (end - now_us() + 999) / 1000;
        FcEvent ev;
        if (left <= 0) {
            errno = ETIMEDOUT;
            return -1;
        }
        int r = next_card_event(&ev, (int)left);
        if (r < 0)
            return -1;
        if (r == 1 && ev.type == FC_EV_INFO) {
            *info = ev.info;
            return 0;
        }
    }
}

static int send_pointer(bool show)
{
    uint8_t b[4];
    return send_cmd(b, fc_pointer(b, sizeof b, show));
}

int gb_card_pointer(bool show)
{
    pointer_hidden = !show;
    return fd >= 0 ? send_pointer(show) : 0;
}

static void stats_swap(void)
{
    st.swaps++;
    if (st.count == SWAP_RING) {
        st.head = (st.head + 1) % SWAP_RING;
        st.count--;
        st.dropped++;
    }
    st.sent[(st.head + st.count) % SWAP_RING] = now_us();
    st.count++;
}

static void stats_shown(const FcFrameShown *f)
{
    st.events++;
    if (st.have_vsync) {
        unsigned step = (uint16_t)(f->vsync - st.last_vsync);
        st.vsync_step[step <= 1 ? 0 : step >= 4 ? 3 : step - 1]++;
    }
    st.have_vsync = true;
    st.last_vsync = f->vsync;
    if (st.count == 0) {
        st.orphans++;
        return;
    }
    int64_t lat = now_us() - st.sent[st.head];
    st.head = (st.head + 1) % SWAP_RING;
    st.count--;
    st.lat_sum_us += lat;
    st.lat_n++;
    if (lat > st.lat_max_us)
        st.lat_max_us = lat;
}

static void stats_print(void)
{
    if (getenv("GAME_STATS") == NULL)
        return;
    fprintf(stderr, "game: card swaps %u, frame events %u, no event %u (ring dropped %u), "
            "event with no swap %u\n", st.swaps, st.events, st.count + st.dropped, st.dropped,
            st.orphans);
    fprintf(stderr, "game: vsyncs between events: 1 %u, 2 %u, 3 %u, 4+ %u; "
            "swap to event ms avg %u max %u\n", st.vsync_step[0], st.vsync_step[1],
            st.vsync_step[2], st.vsync_step[3],
            st.lat_n ? (unsigned)(st.lat_sum_us / st.lat_n / 1000) : 0u,
            (unsigned)(st.lat_max_us / 1000));
}

static void c_close(void)
{
    if (fd < 0)
        return;
    stats_print();
    // The card keeps a hidden pointer hidden across mode switches: show it
    // before the card goes back (the WM and the kernel also show it when
    // they take the card, for a game that ends without closing).
    if (pointer_hidden)
        (void)send_pointer(true);
    uint8_t b[8];
    // Frame events off first: nothing is left to read once the fd is closed.
    if (fc_frame_events(b, sizeof b, 0, false) > 0)
        (void)write_all(b, 4);
    close(fd);
    fd = -1;
}

static int c_open(const char *title, int w, int h)
{
    (void)title;
    (void)w;
    (void)h;
    if (fd >= 0) {
        errno = EISCONN;
        return -1;
    }
    fd = ace_gpu_open(ACE_GPU_EVENTS);
    if (fd < 0) {
        int err = errno;
        fprintf(stderr, "game: opening the card: %s\n", strerror(err));
        errno = err == ENODEV ? ENODEV : err;
        return -1;
    }
    fc_parser_init(&parser);
    rpos = rlen = 0;
    memset(slot_used, 0, sizeof slot_used);
    memset(&st, 0, sizeof st);

    FcInfo info;
    int err = 0;
    if (query_info(&info) < 0) {
        fprintf(stderr, "game: the card didn't answer the info query\n");
        err = ENODEV;
    } else if (info.protocol_version < 5) {
        fprintf(stderr, "game: card protocol %d has no frame events (5 needed)\n",
                info.protocol_version);
        err = ENODEV;
    } else if (send_mode() < 0) {
        err = errno;
    } else if (query_info(&info) < 0) {
        err = ENODEV;
    } else if (!is_320x240_double(&info)) {
        fprintf(stderr, "game: the card refused 320x240 double-buffered (mode %d, resolution %d)\n",
                info.mode, info.resolution);
        err = ENOMEM;
    } else if (pointer_hidden && send_pointer(false) < 0) {
        err = errno;
    }
    if (err) {
        c_close();
        errno = err;
        return -1;
    }
    return 0;
}

static int c_draw(const uint8_t *bytes, size_t n)
{
    return write_all(bytes, n);
}

static int c_frame_end(void)
{
    uint8_t b[2];
    stats_swap();
    return send_cmd(b, fc_swap(b, sizeof b));
}

static int c_image_alloc(void)
{
    for (int i = 0; i < SLOTS; i++) {
        if (!(slot_used[i / 8] & (1u << (i % 8)))) {
            slot_used[i / 8] |= (uint8_t)(1u << (i % 8));
            return i;
        }
    }
    errno = ENOSPC;
    return -1;
}

static int c_image_free(int slot)
{
    if (slot < 0 || slot >= SLOTS)
        return 0;
    slot_used[slot / 8] &= (uint8_t)~(1u << (slot % 8));
    uint8_t b[8];
    return send_cmd(b, fc_delete_image(b, sizeof b, (uint16_t)slot));
}

static int c_upload(int slot, const void *fvb, size_t n)
{
    uint8_t *b = malloc(n + 8);
    if (b == NULL) {
        errno = ENOMEM;
        return -1;
    }
    int r = send_cmd(b, fc_upload_image(b, n + 8, (uint16_t)slot, fvb, (uint32_t)n));
    free(b);
    return r;
}

// Keyboard, mouse, "frame shown" and Expose go to the game, as the card's
// events of window 0 (the screen). An info that isn't 320x240 double means
// the card went back to terminal mode (kshell ran): switch again; the game
// gets LOST and re-uploads its images, as in a window.
static int c_event_next(wm_event *ev, int timeout_ms)
{
    int64_t end = timeout_ms < 0 ? 0 : now_us() + (int64_t)timeout_ms * 1000;
    for (;;) {
        int left = -1;
        if (timeout_ms >= 0) {
            int64_t l = (end - now_us() + 999) / 1000;
            left = l > 0 ? (int)l : 0;
        }
        FcEvent c;
        int r = next_card_event(&c, left);
        if (r <= 0)
            return r;
        switch (c.type) {
        case FC_EV_KEYBOARD:
        case FC_EV_MOUSE_BUTTON:
        case FC_EV_MOUSE_MOTION:
        case FC_EV_FRAME_SHOWN:
            stats_shown(&c.frame_shown);
            *ev = (wm_event){ .type = WM_EV_CARD, .card = c };
            return 1;
        case FC_EV_EXPOSE:
            *ev = (wm_event){ .type = WM_EV_CARD, .card = c };
            return 1;
        case FC_EV_INFO:
            if (is_320x240_double(&c.info))
                break;
            fprintf(stderr, "game: the card left full screen (mode %d): switching again\n",
                    c.info.mode);
            if (send_mode() < 0)
                return -1;
            *ev = (wm_event){ .type = WM_EV_LOST };
            return 1;
        case FC_EV_ASPECT_CHANGED:
            // 320x240 is 4:3: the card pillarboxes it on a 16:9 monitor, so
            // the game has nothing to redraw.
            break;
        case FC_EV_ERROR:
            fprintf(stderr, "game: the card's event stream is out of step\n");
            break;
        default:
            break;
        }
    }
}

const gbackend gb_card = {
    .open = c_open, .close = c_close, .draw = c_draw, .frame_end = c_frame_end,
    .image_alloc = c_image_alloc, .image_free = c_image_free, .upload = c_upload,
    .event_next = c_event_next, .paced = true,
};
