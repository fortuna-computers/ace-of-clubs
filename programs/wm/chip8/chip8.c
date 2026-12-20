// chip8: a CHIP-8, SUPER-CHIP and XO-CHIP emulator in a game window (task 14.27c).
// The core is chip8_cpu.c (pure); chip8_screen.c turns its screen into rectangles;
// chip8_keys.c maps the keyboard to the keypad. This file: options, ROM loading and
// the game loop. Usage: chip8 [-m chip8|schip|xochip] [-s IPF] [-q QUIRKS] [-t FRAMES] [-v] ROM
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <game.h>

#include "chip8_cpu.h"
#include "chip8_keys.h"
#include "chip8_screen.h"

#define KEY_F5 (GAME_KEY_F1 + 4)
#define KEY_F6 (GAME_KEY_F1 + 5)
#define KEY_F7 (GAME_KEY_F1 + 6)
#define KEY_F8 (GAME_KEY_F1 + 7)
#define IPF_MAX 50000
#define STATUS_Y 228
#define RECT_BYTES 11               // what one rectangle costs on the link

static const char *const quirk_names[] = { "vfreset", "memory", "vblank", "clip", "shift", "jump" };

typedef struct {
    ch8 core;
    ch8s_state shown;
    uint8_t rom[65536];
    size_t rom_len;
    const char *path, *name;
    int mode, ipf;
    unsigned quirks;
    uint16_t keys;
    bool paused;
    int sfx;                         // the buzzer's handle, -1 when silent
    double sfx_hz;
    // -v figures
    unsigned frames, max_rects;
    int frame_rects;
} app;

static app a;

// ---- options ----

static void usage(void)
{
    fprintf(stderr, "usage: chip8 [-m chip8|schip|xochip] [-s IPF] [-q +name,-name,...] [-t FRAMES] [-v] ROM\n"
                    "quirks: vfreset memory vblank clip shift jump\n");
}

static int mode_named(const char *s)
{
    if (strcmp(s, "chip8") == 0) return CH8_CHIP8;
    if (strcmp(s, "schip") == 0) return CH8_SCHIP;
    if (strcmp(s, "xochip") == 0) return CH8_XOCHIP;
    return -1;
}

static int mode_of_path(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (dot != NULL && strcmp(dot, ".sc8") == 0) return CH8_SCHIP;
    if (dot != NULL && strcmp(dot, ".xo8") == 0) return CH8_XOCHIP;
    return CH8_CHIP8;
}

static int default_ipf(int mode)
{
    return mode == CH8_CHIP8 ? 15 : mode == CH8_SCHIP ? 30 : 1000;
}

// Applies a comma list of +name / -name to *q; false (and a message) on a bad item.
static bool apply_quirks(const char *list, unsigned *q)
{
    // No strtok in the ABI: walk the list by hand.
    for (const char *p = list; *p != '\0';) {
        size_t len = strcspn(p, ",");
        char item[16];
        if (len >= sizeof item || len < 2 || (p[0] != '+' && p[0] != '-')) {
            fprintf(stderr, "chip8: -q: '%.*s' is not +name or -name\n", (int)len, p);
            return false;
        }
        memcpy(item, p, len);
        item[len] = '\0';
        unsigned bit = 0;
        for (unsigned k = 0; k < sizeof quirk_names / sizeof *quirk_names; k++)
            if (strcmp(item + 1, quirk_names[k]) == 0)
                bit = 1u << k;
        if (bit == 0) {
            fprintf(stderr, "chip8: -q: unknown quirk '%s'\n", item + 1);
            return false;
        }
        if (item[0] == '+') *q |= bit; else *q &= ~bit;
        p += len + (p[len] == ',');
    }
    return true;
}

// ---- ROM ----

static int load_rom(void)
{
    FILE *f = fopen(a.path, "rb");
    if (f == NULL)
        return -1;
    a.rom_len = fread(a.rom, 1, sizeof a.rom, f);
    int err = ferror(f) ? (errno ? errno : EIO) : 0;
    bool more = !err && fgetc(f) != EOF;
    fclose(f);
    if (err) {
        errno = err;
        return -1;
    }
    if (more) {
        errno = EFBIG;
        return -1;
    }
    return 0;
}

static void reset_core(uint32_t seed)
{
    ch8_init(&a.core, a.mode, a.quirks, seed);
    ch8_load(&a.core, a.rom, a.rom_len);       // the size was checked in main
    a.core.pitch = 64;                         // XO-CHIP's default: 4000 Hz
    a.keys = 0;
    ch8s_forget(&a.shown);
}

// ---- headless: -t ----

static int run_headless(int frames)
{
    reset_core(1);
    for (int k = 0; k < frames && !a.core.halted; k++)
        ch8_frame(&a.core, a.ipf);
    int step = a.mode == CH8_CHIP8 ? 2 : 1;       // the same text as the host test's snapshots
    for (int y = 0; y < CH8_H; y += step) {
        char line[CH8_W + 1];
        int n = 0;
        for (int x = 0; x < CH8_W; x += step) {
            unsigned p = a.core.screen[y][x];
            line[n++] = p == 0 ? '.' : a.mode == CH8_XOCHIP ? (char)('0' + p) : '#';
        }
        line[n] = '\0';
        puts(line);
    }
    if (a.core.halted && a.core.error[0] != '\0') {
        fprintf(stderr, "chip8: %s: %s\n", a.name, a.core.error);
        return 1;
    }
    return 0;
}

// ---- the window ----

// Card palette (sdk/ace.pal): 15 white; plane 2 the nearest to Octo's #FF6600 (10);
// both planes a red (8): the nearest to #662200 is a dark green or black, which read wrong.
static const uint8_t colors[4] = { 0, 15, 10, 8 };

static void rect_cb(int x, int y, int w, int h, uint8_t color, void *user)
{
    (void)user;
    game_rect(x, y, w, h, color, true);
    a.frame_rects++;
}

// The buzzer: a held square wave while ST > 0. XO-CHIP's pattern is approximated by the
// pitch and the pattern's bit transitions (OPEN_QUESTIONS "CHIP-8 (14.27)").
static double buzzer_hz(void)
{
    if (a.mode != CH8_XOCHIP)
        return 440;
    int transitions = 0;
    for (int k = 0; k < 128; k++)
        if (((a.core.pattern[k >> 3] >> (7 - (k & 7))) & 1) != ((a.core.pattern[((k + 1) & 127) >> 3] >> (7 - (((k + 1) & 127) & 7))) & 1))
            transitions++;
    if (transitions == 0)
        return 440;
    double hz = 4000.0 * pow(2.0, (a.core.pitch - 64) / 48.0) * (transitions / 2.0) / 128.0;
    return hz < 20 ? 20 : hz > 20000 ? 20000 : hz;
}

static void sound(void)
{
    bool on = a.core.st > 0 && !a.paused && !a.core.halted;
    if (!on) {
        if (a.sfx >= 0) {
            game_sfx_stop(a.sfx);
            a.sfx = -1;
        }
        return;
    }
    double hz = buzzer_hz();
    if (a.sfx < 0) {
        game_sfx s = { .wave = ACE_SYNTH_SQUARE, .level = 40, .hz = (uint16_t)hz, .ms = 0 };
        a.sfx = game_sfx_play(&s);
        a.sfx_hz = hz;
    } else if (hz != a.sfx_hz) {
        game_sfx_set(a.sfx, (uint32_t)hz, 40);
        a.sfx_hz = hz;
    }
}

static void update(void *user)
{
    (void)user;
    if (!a.paused && !a.core.halted) {
        ch8_set_keys(&a.core, a.keys);
        ch8_frame(&a.core, a.ipf);
    }
    sound();
}

static void draw(void *user)
{
    (void)user;
    ch8s_layout l = ch8s_layout_for(a.mode);
    if (a.shown.last[0] == 0xFF && a.shown.prev[0] == 0xFF)
        game_clear(0);                              // the border, once per full redraw
    a.frame_rects = 0;
    ch8s_diff(&a.shown, &a.core.screen[0][0], CH8_W, &l, colors, rect_cb, NULL);
    a.frames++;
    if ((unsigned)a.frame_rects > a.max_rects)
        a.max_rects = (unsigned)a.frame_rects;

    static const char *const mode_names[] = { "CHIP-8", "SUPER-CHIP", "XO-CHIP" };
    char line[96];
    if (a.core.halted && a.core.error[0] != '\0')
        snprintf(line, sizeof line, "%.50s", a.core.error);
    else
        snprintf(line, sizeof line, "%.24s  %s  IPF %d%s", a.name, mode_names[a.mode], a.ipf,
                 a.paused ? "  PAUSED" : a.core.halted ? "  END" : "");
    game_rect(0, STATUS_Y, GAME_W, 12, 0, true);
    game_text(2, STATUS_Y, 4, 15, 0, line);
}

static void set_ipf(int ipf)
{
    a.ipf = ipf < 1 ? 1 : ipf > IPF_MAX ? IPF_MAX : ipf;
}

static void event(const game_event *ev, void *user)
{
    (void)user;
    switch (ev->type) {
    case GAME_EV_QUIT:
        game_quit();
        break;
    case GAME_EV_EXPOSE:
        ch8s_forget(&a.shown);
        break;
    case GAME_EV_KEY_UP: {
        int k = ch8k_pad(ev->key);
        if (k >= 0)
            a.keys &= (uint16_t)~(1u << k);
        break;
    }
    case GAME_EV_KEY_DOWN: {
        int k = ch8k_pad(ev->key);
        if (k >= 0) {
            a.keys |= (uint16_t)(1u << k);
        } else if (ev->key == GAME_KEY_ESCAPE) {
            game_quit();
        } else if (ev->key == KEY_F5) {
            reset_core((uint32_t)game_ticks() | 1);
        } else if (ev->key == KEY_F6) {
            set_ipf(a.ipf / 2);
        } else if (ev->key == KEY_F7) {
            set_ipf(a.ipf * 2);
        } else if (ev->key == KEY_F8) {
            a.paused = !a.paused;
        }
        break;
    }
    default:
        break;
    }
}

static int run_window(bool verbose)
{
    char title[64];
    snprintf(title, sizeof title, "CHIP-8: %.40s", a.name);
    if (game_open(title, 0) < 0) {
        fprintf(stderr, "chip8: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    a.sfx = -1;
    reset_core((uint32_t)game_ticks() | 1);
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, NULL);
    if (r < 0)
        fprintf(stderr, "chip8: game_run: %s\n", strerror(errno));
    if (a.sfx >= 0)
        game_sfx_stop(a.sfx);
    game_close();
    if (verbose)
        fprintf(stderr, "chip8: %u frames, largest frame %u rectangles (%u bytes)\n",
                a.frames, a.max_rects, a.max_rects * RECT_BYTES);
    return r < 0 ? 1 : 0;
}

int main(int argc, char **argv)
{
    int mode = -1, ipf = 0, frames = -1;
    const char *quirks = NULL;
    bool verbose = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
        const char *o = argv[i];
        if (strcmp(o, "-v") == 0) {
            verbose = true;
        } else if ((strcmp(o, "-m") == 0 || strcmp(o, "-s") == 0 || strcmp(o, "-q") == 0 ||
                    strcmp(o, "-t") == 0) && i + 1 < argc) {
            const char *v = argv[++i];
            char *end;
            if (o[1] == 'm') {
                mode = mode_named(v);
                if (mode < 0) { usage(); return 2; }
            } else if (o[1] == 'q') {
                quirks = v;
            } else {
                long n = strtol(v, &end, 10);
                if (*v == '\0' || *end != '\0' || n < (o[1] == 's' ? 1 : 0) || n > (o[1] == 's' ? IPF_MAX : 1000000)) {
                    usage();
                    return 2;
                }
                if (o[1] == 's') ipf = (int)n; else frames = (int)n;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (i != argc - 1) {
        usage();
        return 2;
    }
    a.path = argv[i];
    const char *slash = strrchr(a.path, '/');
    a.name = slash != NULL ? slash + 1 : a.path;
    a.mode = mode >= 0 ? mode : mode_of_path(a.path);
    a.ipf = ipf > 0 ? ipf : default_ipf(a.mode);
    a.quirks = ch8_quirks_for(a.mode);
    if (quirks != NULL && !apply_quirks(quirks, &a.quirks))
        return 2;
    if (load_rom() < 0) {
        fprintf(stderr, "chip8: %s: %s\n", a.path, strerror(errno));
        return 1;
    }
    ch8_init(&a.core, a.mode, a.quirks, 1);
    if (ch8_load(&a.core, a.rom, a.rom_len) < 0) {
        fprintf(stderr, "chip8: %s: %s\n", a.path, strerror(EFBIG));
        return 1;
    }
    return frames >= 0 ? run_headless(frames) : run_window(verbose);
}
