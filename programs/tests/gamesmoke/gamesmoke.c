// gamesmoke: a smoke test of the card's game features, protocol 5 (task
// 9.17c), run from sh with no window manager. Graphics-mode double buffering
// paced by "frame shown" events, graphics-mode scroll, then a GUI-mode
// window with its own back buffer (0x9B-0x9D): swaps at an even and an odd
// x, scroll into the back buffer, a window over it, and the slot memory the
// buffers take. One line per phase, then "gamesmoke: N passed, M failed";
// exit 0 only if all passed. Figures, not only checks: they are what the
// game library (9.17d-f) is built on.
#include <ace/gpu.h>
#include <errno.h>
#include <fortuna_client.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define W 320
#define H 240
#define SPRITES 20
#define SLOT 1
#define WIN 1                     // the double-buffered window
#define WIN2 2                    // the one laid over it
#define WIN_Y 100
#define BUFFERS_BYTES (2 * ((W + 1) / 2) * H)   // 0x9B's cost for a W x H client
#define MAX_FRAMES 120
#define IN_FLIGHT 2               // frames sent ahead of the last one shown
#define FRAMES_TIMEOUT_US 5000000

static int fd;
static FcParser parser;
static const char *phase = "info";
static int passed, failed;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (cond)                                                                      \
            passed++;                                                                  \
        else {                                                                         \
            failed++;                                                                  \
            printf("gamesmoke: %s: FAIL line %d: %s\n", phase, __LINE__, #cond);       \
        }                                                                              \
    } while (0)

// ---- commands

typedef struct {
    uint8_t b[1024];
    size_t n;
} cmd_t;

static void add(cmd_t *c, int k)
{
    if (k < 0) {
        fprintf(stderr, "gamesmoke: command buffer full\n");
        exit(3);
    }
    c->n += (size_t)k;
}

#define ADD(c, fn, ...) add(&(c), fn((c).b + (c).n, sizeof (c).b - (c).n __VA_OPT__(,) __VA_ARGS__))

static void send(cmd_t *c)
{
    if (write(fd, c->b, c->n) != (ssize_t)c->n) {
        fprintf(stderr, "gamesmoke: %s: write: %s\n", phase, strerror(errno));
        exit(1);
    }
    c->n = 0;
}

static long long now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

// ---- events: what came back, recorded for the phases to check

static struct {
    int shown;                          // frame-shown events since reset_events
    uint16_t vsync[MAX_FRAMES];
    long long at[MAX_FRAMES];
    uint16_t shown_window;
    int exposes;                        // Exposes of WIN's client area
    FcExpose expose;                    // the last of them
    int echo;                           // last echo byte, -1 none
    bool info_came;
    FcInfo info;
    int errors;                         // FC_EV_ERROR: stream out of step
} got;

static void reset_events(void)
{
    got.shown = 0;
    got.exposes = 0;
    got.echo = -1;
    got.info_came = false;
}

static void handle(const FcEvent *ev)
{
    switch (ev->type) {
    case FC_EV_FRAME_SHOWN:
        if (got.shown < MAX_FRAMES) {
            got.vsync[got.shown] = ev->frame_shown.vsync;
            got.at[got.shown] = now_us();
        }
        got.shown++;
        got.shown_window = ev->window;
        break;
    case FC_EV_EXPOSE:
        if (ev->window == WIN && ev->part == FC_PART_CLIENT) {
            got.exposes++;
            got.expose = ev->expose;
        }
        break;
    case FC_EV_ECHO:
        got.echo = ev->echo;
        break;
    case FC_EV_INFO:
        got.info = ev->info;
        got.info_came = true;
        break;
    case FC_EV_ERROR:
        got.errors++;
        break;
    default:
        break;
    }
}

// Read what the card sent within wait_ms (0: only what is there now).
static void pump(int wait_ms)
{
    struct pollfd p = { .fd = fd, .events = POLLIN };
    while (poll(&p, 1, wait_ms) == 1) {
        uint8_t buf[256];
        ssize_t n = read(fd, buf, sizeof buf);
        if (n <= 0)
            return;
        for (ssize_t i = 0; i < n; i++) {
            FcEvent ev;
            if (fc_parser_feed(&parser, buf[i], &ev))
                handle(&ev);
        }
        wait_ms = 0;
    }
}

// Send an echo after what was sent and wait for it: everything before it
// has been carried out, and its events have come. False on a timeout.
static bool sync_card(int timeout_ms)
{
    static uint8_t next;
    uint8_t byte = ++next;
    cmd_t c = { .n = 0 };
    ADD(c, fc_echo, byte);
    send(&c);
    long long end = now_us() + (long long)timeout_ms * 1000;
    while (got.echo != byte && now_us() < end)
        pump(20);
    return got.echo == byte;
}

static bool query_info(void)
{
    cmd_t c = { .n = 0 };
    got.info_came = false;
    ADD(c, fc_info);
    send(&c);
    long long end = now_us() + 1000000;
    while (!got.info_came && now_us() < end)
        pump(20);
    return got.info_came;
}

// ---- drawing

// A 32x16 FVB, uncompressed, transparent 0: two 16x16 frames of a diamond.
static uint8_t fvb[9 + 16 * 16] = { 'F', 'B', 1, 32, 0, 16, 0, 0, 0 };

static void build_sprite(void)
{
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 32; x++) {
            int fx = x % 16;
            int d = abs(2 * fx - 15) + abs(2 * y - 15);   // diamond, in half pixels
            uint8_t color = d < 16 ? (x < 16 ? 10 : 12) : d < 20 ? 15 : 0;
            uint8_t *b = &fvb[9 + y * 16 + x / 2];
            *b |= x % 2 ? color : (uint8_t)(color << 4);
        }
}

static void upload_sprite(void)
{
    static cmd_t c;   // 7 + 265 bytes
    c.n = 0;
    ADD(c, fc_upload_image, SLOT, fvb, sizeof fvb);
    send(&c);
}

// One frame: clear and SPRITES sprites, then the swap.
static void frame(cmd_t *c, int f, int window)
{
    ADD(*c, fc_clear, 1);
    for (int i = 0; i < SPRITES; i++) {
        FcImageOptions o = { .region = true, .rx = (uint16_t)(((f / 8 + i) % 2) * 16),
                             .ry = 0, .rw = 16, .rh = 16 };
        ADD(*c, fc_image_advanced, (int16_t)((i * 37 + f * 2) % (W - 16)),
            (int16_t)((i * 23 + f) % (H - 16)), SLOT, &o);
    }
    if (window == 0)
        ADD(*c, fc_swap);
    else
        ADD(*c, fc_swap_window, (uint16_t)window);
}

// Send n frames, at most IN_FLIGHT ahead of the last one shown, and
// measure: fps, VSyncs missed, the time from a swap's write to its event.
// window 0: graphics mode (fc_swap), else that window (fc_swap_window).
static void run_frames(int n, int window)
{
    long long written[MAX_FRAMES];
    reset_events();
    long long start = now_us(), end = start + FRAMES_TIMEOUT_US;
    int sent = 0;
    while (got.shown < n && now_us() < end) {
        if (sent < n && sent - got.shown < IN_FLIGHT) {
            cmd_t c = { .n = 0 };
            frame(&c, sent, window);
            written[sent] = now_us();
            send(&c);
            sent++;
            pump(0);
        } else
            pump(20);
    }
    int shown = got.shown < n ? got.shown : n;
    CHECK(got.shown == n);
    CHECK(shown == 0 || got.shown_window == window);
    int gaps = 0;
    bool increasing = true;
    for (int k = 1; k < shown; k++) {
        uint16_t d = (uint16_t)(got.vsync[k] - got.vsync[k - 1]);
        if (d == 0 || d > 0x8000)
            increasing = false;
        else if (d > 1)
            gaps++;
    }
    CHECK(increasing);
    long long lmin = 0, lmax = 0, lsum = 0;
    for (int k = 0; k < shown; k++) {
        long long l = got.at[k] - written[k];
        if (k == 0 || l < lmin)
            lmin = l;
        if (l > lmax)
            lmax = l;
        lsum += l;
    }
    long long elapsed = shown ? got.at[shown - 1] - start : 1;
    printf("gamesmoke: %s: %d/%d frames shown in %lld ms, %lld.%lld fps, %d VSync gap(s), "
           "vsync %u..%u, swap to event min %lld.%lld avg %lld.%lld max %lld.%lld ms\n",
           phase, got.shown, n, elapsed / 1000, shown * 1000000LL / elapsed,
           shown * 10000000LL / elapsed % 10, gaps, shown ? got.vsync[0] : 0,
           shown ? got.vsync[shown - 1] : 0, lmin / 1000, lmin / 100 % 10,
           shown ? lsum / shown / 1000 : 0, shown ? lsum / shown / 100 % 10 : 0, lmax / 1000,
           lmax / 100 % 10);
}

// ---- phases

static bool phase_info(void)
{
    phase = "info";
    CHECK(query_info());
    if (!got.info_came) {
        printf("gamesmoke: info: no answer from the card\n");
        return false;
    }
    printf("gamesmoke: info: protocol %u, mode %u, double-buffered windows %s, memory %lu free "
           "of %lu, largest block %lu, SPI %u kHz\n",
           got.info.protocol_version, got.info.mode, got.info.window_double_buffer ? "yes" : "no",
           (unsigned long)got.info.available_memory, (unsigned long)got.info.total_memory,
           (unsigned long)got.info.largest_free_block, got.info.max_spi_clock_khz);
    CHECK(got.info.protocol_version >= 5);
    CHECK(got.info.window_double_buffer);
    if (got.info.protocol_version < 5 || !got.info.window_double_buffer) {
        printf("gamesmoke: info: the card has no double-buffered windows or frame events "
               "(needs protocol 5 and info bit 5)\n");
        return false;
    }
    return true;
}

static void phase_full(void)
{
    phase = "full";
    cmd_t c = { .n = 0 };
    ADD(c, fc_mode_switch, FC_MODE_DOUBLE, FC_RESOLUTION_320X240);
    send(&c);
    CHECK(query_info());
    CHECK(got.info.mode == FC_MODE_DOUBLE && got.info.resolution == FC_RESOLUTION_320X240);
    upload_sprite();
    ADD(c, fc_frame_events, 0, true);
    send(&c);
    run_frames(MAX_FRAMES, 0);

    // Frame events off: swaps go on, no event comes.
    ADD(c, fc_frame_events, 0, false);
    send(&c);
    reset_events();
    long long start = now_us();
    for (int f = 0; f < 60; f++) {
        frame(&c, f, 0);
        send(&c);
        pump(0);
    }
    CHECK(sync_card(3000));
    long long t = now_us() - start;
    CHECK(got.shown == 0);
    printf("gamesmoke: full: events off: 60 swaps in %lld ms, %d frame event(s)\n", t / 1000,
           got.shown);
}

static void phase_scroll(void)
{
    phase = "scroll";
    cmd_t c = { .n = 0 };
    long long start = now_us();
    for (int i = 0; i < 60; i++)
        ADD(c, fc_scroll, 0, 1, 0);
    send(&c);
    CHECK(sync_card(3000));
    long long t = now_us() - start;
    printf("gamesmoke: scroll: 60 scrolls by (0, 1) in %lld.%lld ms, %lld us each\n", t / 1000,
           t / 100 % 10, t / 60);
}

static void create_window(uint16_t id, int16_t x, int16_t y)
{
    cmd_t c = { .n = 0 };
    FcWindow w = { .id = id, .x = x, .y = y, .w = W, .h = H, .background = 0 };
    ADD(c, fc_create_window, &w);
    send(&c);
}

static void phase_gui(void)
{
    phase = "gui";
    cmd_t c = { .n = 0 };
    ADD(c, fc_mode_switch, FC_MODE_GUI, FC_RESOLUTION_640X480);
    send(&c);
    upload_sprite();
    create_window(WIN, 100, WIN_Y);
    ADD(c, fc_set_target, WIN, FC_PART_CLIENT);
    send(&c);
    CHECK(sync_card(1000));   // the window's first Exposes go by
    CHECK(query_info());
    CHECK(got.info.mode == FC_MODE_GUI);
    uint32_t free_before = got.info.available_memory;

    reset_events();
    ADD(c, fc_double_buffer, WIN, true);
    send(&c);
    CHECK(sync_card(1000));
    CHECK(got.exposes == 1);
    CHECK(got.expose.x == 0 && got.expose.y == 0 && got.expose.w == W && got.expose.h == H);
    printf("gamesmoke: gui: double buffer on: %d Expose(s), last %d,%d %ux%u\n", got.exposes,
           got.expose.x, got.expose.y, got.expose.w, got.expose.h);
    CHECK(query_info());
    uint32_t free_on = got.info.available_memory;

    ADD(c, fc_frame_events, WIN, true);
    send(&c);
    run_frames(MAX_FRAMES, WIN);
    printf("gamesmoke: gui: (above: client at x 100, even)\n");

    ADD(c, fc_configure_window, WIN, 101, WIN_Y, W, H);
    send(&c);
    run_frames(60, WIN);
    printf("gamesmoke: gui: (above: client at x 101, odd)\n");

    // Scroll into the back buffer, then swap: the card repaints, no Expose.
    reset_events();
    for (int i = 0; i < 30; i++)
        ADD(c, fc_scroll, 0, 1, 0);
    ADD(c, fc_swap_window, WIN);
    send(&c);
    CHECK(sync_card(1000));
    CHECK(got.exposes == 0);
    printf("gamesmoke: gui: 30 scrolls of the back buffer + swap: %d Expose(s)\n", got.exposes);

    // A window over half of it, gone again: the card repaints from the front.
    reset_events();
    create_window(WIN2, 101 + W / 2, WIN_Y + H / 2);
    CHECK(sync_card(1000));
    ADD(c, fc_destroy_window, WIN2);
    send(&c);
    CHECK(sync_card(1000));
    CHECK(got.exposes == 0);
    printf("gamesmoke: gui: a window over it, destroyed: %d Expose(s)\n", got.exposes);

    ADD(c, fc_frame_events, WIN, false);
    ADD(c, fc_double_buffer, WIN, false);
    send(&c);
    CHECK(query_info());
    uint32_t free_off = got.info.available_memory;

    phase = "memory";
    long taken = (long)free_before - (long)free_on;
    printf("gamesmoke: memory: free %lu before, %lu with the buffers (%ld taken, %d expected), "
           "%lu after\n",
           (unsigned long)free_before, (unsigned long)free_on, taken, BUFFERS_BYTES,
           (unsigned long)free_off);
    // Block headers and alignment may add a little.
    CHECK(taken >= BUFFERS_BYTES && taken <= BUFFERS_BYTES + 256);
    CHECK(free_off == free_before);

    phase = "gui";
    ADD(c, fc_destroy_window, WIN);
    send(&c);
    CHECK(sync_card(1000));
}

int main(void)
{
    fd = ace_gpu_open(ACE_GPU_EVENTS);
    if (fd < 0) {
        fprintf(stderr, "gamesmoke: no graphics card: %s\n", strerror(errno));
        return 1;
    }
    fc_parser_init(&parser);
    got.echo = -1;
    build_sprite();
    if (phase_info()) {
        phase_full();
        phase_scroll();
        phase_gui();
    }
    if (got.errors)
        printf("gamesmoke: %d event(s) out of step\n", got.errors);
    CHECK(got.errors == 0);
    close(fd);   // the card goes back to terminal mode
    printf("gamesmoke: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
