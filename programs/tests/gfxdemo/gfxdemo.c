// gfxdemo: a visual check of the graphics card's fds (task 9.0.1). Draws
// lines, rectangles, circles, text and a bouncing ball, one frame per
// fc_swap (paced by the echo sent after it), and shows the last keyboard or
// mouse event as text. Esc quits, and the shell's screen comes back. After
// kshell (an info event saying terminal mode), it switches back and goes on.
#include <ace/gpu.h>
#include <errno.h>
#include <fortuna_client.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define W 320
#define H 240
#define BALL 10
#define HID_ESC 0x29

typedef struct {
    uint8_t b[2048];
    size_t n;
} cmd_t;

static void add(cmd_t *c, int k)
{
    if (k < 0) {
        fprintf(stderr, "gfxdemo: command buffer full\n");
        exit(3);
    }
    c->n += (size_t)k;
}

#define ADD(c, fn, ...) add(&(c), fn((c).b + (c).n, sizeof (c).b - (c).n __VA_OPT__(,) __VA_ARGS__))

static int fd;
static FcParser parser;
static FcMode mode;
static char last_event[64] = "press keys, move the mouse; Esc quits";
static bool quit;

static void send(const cmd_t *c)
{
    if (write(fd, c->b, c->n) != (ssize_t)c->n) {
        fprintf(stderr, "gfxdemo: write: %s\n", strerror(errno));
        exit(1);
    }
}

static void enter_mode(void)
{
    cmd_t c = { 0 };
    ADD(c, fc_mode_switch, mode, FC_RESOLUTION_320X240);
    ADD(c, fc_motion_events, 0, true);
    send(&c);
}

static void handle(const FcEvent *ev)
{
    switch (ev->type) {
    case FC_EV_KEYBOARD:
        if (ev->pressed && ev->key.hid == HID_ESC)
            quit = true;
        if (ev->key.ch >= 0x20 && ev->key.ch < 0x7F)
            snprintf(last_event, sizeof last_event, "key %s: '%c' (hid 0x%02X, mods %X)",
                     ev->pressed ? "down" : "up", (char)ev->key.ch, ev->key.hid, ev->modifiers);
        else
            snprintf(last_event, sizeof last_event, "key %s: hid 0x%02X, mods %X",
                     ev->pressed ? "down" : "up", ev->key.hid, ev->modifiers);
        break;
    case FC_EV_MOUSE_BUTTON:
        snprintf(last_event, sizeof last_event, "button %u %s at %d,%d", ev->mouse_button.button,
                 ev->pressed ? "down" : "up", ev->mouse_button.x, ev->mouse_button.y);
        break;
    case FC_EV_MOUSE_MOTION:
        snprintf(last_event, sizeof last_event, "mouse at %d,%d (moved %d,%d)",
                 ev->mouse_motion.x, ev->mouse_motion.y, ev->mouse_motion.dx,
                 ev->mouse_motion.dy);
        break;
    case FC_EV_INFO:
        // Someone else (kshell) switched the card: take it back.
        if (ev->info.mode != mode) {
            snprintf(last_event, sizeof last_event, "card was in mode %u: redrawn",
                     ev->info.mode);
            enter_mode();
        }
        break;
    default:
        break;
    }
}

// Handle events until the echo of frame comes (or, with wait 0, until none
// is left). Returns whether the echo came.
static bool events(int wait_ms, int frame)
{
    for (;;) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, wait_ms) != 1)
            return false;
        uint8_t buf[256];
        ssize_t n = read(fd, buf, sizeof buf);
        bool echoed = false;
        for (ssize_t i = 0; i < n; i++) {
            FcEvent ev;
            if (!fc_parser_feed(&parser, buf[i], &ev))
                continue;
            if (ev.type == FC_EV_ECHO && ev.echo == (uint8_t)frame)
                echoed = true;
            else
                handle(&ev);
        }
        if (echoed)
            return true;
    }
}

static void draw(cmd_t *c, int frame, int bx, int by)
{
    ADD(*c, fc_clear, 0);
    for (int i = 0; i < 16; i++)
        ADD(*c, fc_rect, (int16_t)(8 + i * 19), 8, 16, 16, (uint8_t)i, true);
    for (int i = 0; i < 8; i++)
        ADD(*c, fc_line, 8, 40, (int16_t)(8 + i * 40), 120, (uint8_t)(9 + i % 7));
    ADD(*c, fc_rect, 4, 4, W - 8, H - 8, 15, false);
    ADD(*c, fc_circle, 250, 80, (uint16_t)(20 + frame % 20), 11, false);
    const char *title = "Ace of Clubs: gfxdemo";
    ADD(*c, fc_text, 8, 130, FC_FONT_FORTUNA, 14, FC_TRANSPARENT, title, (uint16_t)strlen(title));
    ADD(*c, fc_text, 8, H - 24, FC_FONT_FORTUNA, 15, 1, last_event, (uint16_t)strlen(last_event));
    ADD(*c, fc_circle, (int16_t)bx, (int16_t)by, BALL, 12, true);
}

int main(void)
{
    fd = ace_gpu_open(ACE_GPU_EVENTS);
    if (fd < 0) {
        fprintf(stderr, "gfxdemo: no graphics card: %s\n", strerror(errno));
        return 1;
    }
    fc_parser_init(&parser);

    // Double buffering when the card can at this resolution.
    cmd_t c = { 0 };
    ADD(c, fc_info);
    send(&c);
    mode = FC_MODE_SINGLE;
    for (;;) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, 500) != 1)
            break;
        uint8_t buf[64];
        ssize_t n = read(fd, buf, sizeof buf);
        bool got = false;
        for (ssize_t i = 0; i < n; i++) {
            FcEvent ev;
            if (fc_parser_feed(&parser, buf[i], &ev) && ev.type == FC_EV_INFO) {
                if (ev.info.resolutions_double & FC_RES_320X240)
                    mode = FC_MODE_DOUBLE;
                got = true;
            }
        }
        if (got)
            break;
    }
    enter_mode();

    int bx = 60, by = 160, dx = 3, dy = 2;
    for (int frame = 0; !quit; frame++) {
        c.n = 0;
        draw(&c, frame, bx, by);
        ADD(c, fc_swap);
        ADD(c, fc_echo, (uint8_t)frame);
        send(&c);
        if (!events(1000, frame))
            snprintf(last_event, sizeof last_event, "frame %d: no echo in 1 s", frame);
        bx += dx;
        by += dy;
        if (bx < 4 + BALL || bx > W - 5 - BALL)
            dx = -dx;
        if (by < 140 + BALL || by > H - 30 - BALL)
            dy = -dy;
    }
    close(fd);   // the last gpu fd: the card goes back to terminal mode
    return 0;
}
