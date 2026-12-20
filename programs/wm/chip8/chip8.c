// chip8: a CHIP-8, SUPER-CHIP and XO-CHIP emulator in a game window (task 14.27c).
// The core is chip8_cpu.c (pure); chip8_screen.c turns its screen into rectangles;
// chip8_keys.c maps the keyboard to the keypad. This file: options, ROM loading and
// the game loop. Usage: chip8 [-m chip8|schip|xochip] [-s IPF] [-q QUIRKS] [-t FRAMES] [-v] [ROM|DIR]
// Without a ROM (or with a folder) the list in chip8_pick.c comes first.
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <game.h>

#include "chip8_cpu.h"
#include "chip8_index.h"
#include "chip8_keys.h"
#include "chip8_pick.h"
#include "chip8_screen.h"

#define KEY_F1 GAME_KEY_F1
#define KEY_F5 (GAME_KEY_F1 + 4)
#define KEY_F6 (GAME_KEY_F1 + 5)
#define KEY_F7 (GAME_KEY_F1 + 6)
#define KEY_F8 (GAME_KEY_F1 + 7)
#define IPF_MAX 50000
#define STATUS_Y 228
#define RECT_BYTES 11               // what one rectangle costs on the link
#define ROM_DIR "/sys/chip8"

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
    bool help;                       // the key help is showing (F1); the game is paused under it
    int help_todo;                   // frames the help is still to be drawn (one per buffer, 18.10.3)
    int clear_todo;                  // frames the game area is still to be cleared first (one per buffer)
    bool was_paused;                 // paused before the help opened
    bool picking;                    // the list is showing
    bool from_list;                  // the running game came from the list: Esc goes back
    int sfx;                         // the buzzer's handle, -1 when silent
    double sfx_hz;
    // -v figures
    unsigned frames, max_rects;
    int frame_rects;
} app;

static app a;

// What the command line asked for: it wins over the index and the extension.
static struct { int mode, ipf; const char *quirks; } cli = { -1, 0, NULL };

// ---- options ----

static void usage(void)
{
    fprintf(stderr, "usage: chip8 [-m chip8|schip|xochip] [-s IPF] [-q +name,-name,...] [-t FRAMES] [-v] [ROM|DIR]\n"
                    "quirks: vfreset memory vblank clip shift jump\n");
}

static int default_ipf(int mode)
{
    return mode == CH8_CHIP8 ? 15 : mode == CH8_SCHIP ? 30 : 1000;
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

// Sets the machine up for the ROM at path with its index line (NULL: none): the command line
// wins, then the index, then the extension and the mode's defaults. False (and a message)
// when it can't run.
static bool configure(const char *path, const ci_entry *idx)
{
    a.path = path;
    const char *slash = strrchr(path, '/');
    a.name = slash != NULL ? slash + 1 : path;
    a.mode = cli.mode >= 0 ? cli.mode : idx != NULL && idx->mode >= 0 ? idx->mode : ci_mode_of_path(path);
    a.ipf = cli.ipf > 0 ? cli.ipf : idx != NULL && idx->ipf > 0 ? idx->ipf : default_ipf(a.mode);
    a.quirks = ch8_quirks_for(a.mode);
    char msg[64];
    if (idx != NULL && idx->quirks[0] != '\0')
        ci_apply_quirks(idx->quirks, &a.quirks, msg, sizeof msg);      // checked when it was parsed
    if (cli.quirks != NULL && ci_apply_quirks(cli.quirks, &a.quirks, msg, sizeof msg) != NULL) {
        fprintf(stderr, "chip8: -q: %s\n", msg);
        return false;
    }
    if (load_rom() < 0) {
        fprintf(stderr, "chip8: %s: %s\n", path, strerror(errno));
        return false;
    }
    ch8_init(&a.core, a.mode, a.quirks, 1);
    if (ch8_load(&a.core, a.rom, a.rom_len) < 0) {
        fprintf(stderr, "chip8: %s: %s\n", path, strerror(EFBIG));
        return false;
    }
    return true;
}

// The index line of a ROM in its own folder, copied to *out; false when there is none.
static bool index_line(const char *path, ci_entry *out)
{
    const char *slash = strrchr(path, '/');
    char dir[200];
    if (slash == NULL)
        snprintf(dir, sizeof dir, ".");
    else
        snprintf(dir, sizeof dir, "%.*s", slash == path ? 1 : (int)(slash - path), path);
    ci_entry *all = malloc(128 * sizeof *all);
    if (all == NULL)
        return false;
    int n = ci_read_index(dir, all, 128);
    const ci_entry *e = ci_find(all, n, slash != NULL ? slash + 1 : path);
    if (e != NULL)
        *out = *e;
    free(all);
    return e != NULL;
}

// The game area is drawn again in full, into both buffers of the double-buffered window.
static void redraw_all(void)
{
    ch8s_forget(&a.shown);
    a.clear_todo = 2;
}

static void reset_core(uint32_t seed)
{
    ch8_init(&a.core, a.mode, a.quirks, seed);
    ch8_load(&a.core, a.rom, a.rom_len);       // the size was checked in main
    a.core.pitch = 64;                         // XO-CHIP's default: 4000 Hz
    a.keys = 0;
    redraw_all();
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
    bool on = a.core.st > 0 && !a.picking && !a.paused && !a.help && !a.core.halted;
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
    if (!a.picking && !a.paused && !a.help && !a.core.halted) {
        ch8_set_keys(&a.core, a.keys);
        ch8_frame(&a.core, a.ipf);
    }
    sound();
}

// The key help over the game area: the pad with the PC key of each cell, then the program's keys.
static void help_draw(void)
{
    static const char *const lines[] = {
        "F5  reset            F6/F7  speed -/+",
        "F8  pause            Esc    back / quit",
        "Ctrl+Enter  full screen",
    };
    game_rect(0, 0, GAME_W, STATUS_Y, 0, true);
    game_text(2, 8, 4, 15, 0, "CHIP-8 keys (pad=PC key)");
    char row[48];
    for (int r = 0; r < 4; r++) {
        ch8k_help_row(r, row, sizeof row);
        game_text(2, 36 + r * 16, 4, 10, 0, row);
    }
    for (int k = 0; k < 3; k++)
        game_text(2, 112 + k * 14, 4, 15, 0, lines[k]);
    game_text(2, 168, 4, 8, 0, "Any key closes this help");
}

static void draw(void *user)
{
    (void)user;
    if (a.picking) {
        pick_draw();
        return;
    }
    if (a.help) {
        if (a.help_todo > 0) {
            help_draw();
            a.help_todo--;
        }
        return;
    }
    ch8s_layout l = ch8s_layout_for(a.mode);
    if (a.clear_todo > 0) {                         // the border, in both buffers (18.10.3: the other
        game_clear(0);                              // one still held the ROM list and flashed it)
        a.clear_todo--;
    }
    a.frame_rects = 0;
    static uint8_t lit[CH8_H][CH8_W];               // this frame or the one before (18.10.2)
    ch8s_persist(&a.shown, &lit[0][0], &a.core.screen[0][0], sizeof lit);
    ch8s_diff(&a.shown, &lit[0][0], CH8_W, &l, colors, rect_cb, NULL);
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
    game_text(GAME_W - 56, STATUS_Y, 4, 10, 0, "F1 keys");
}

static void set_ipf(int ipf)
{
    a.ipf = ipf < 1 ? 1 : ipf > IPF_MAX ? IPF_MAX : ipf;
}

// A key in the list: Enter on a ROM starts it in this window.
static void list_key(int key)
{
    static char path[240];
    const ci_entry *idx = NULL;
    pick_result r = pick_key(key, path, sizeof path, &idx);
    if (r == PICK_QUIT) {
        game_quit();
    } else if (r == PICK_RUN && configure(path, idx)) {
        a.picking = false;
        a.from_list = true;
        a.paused = false;
        reset_core((uint32_t)game_ticks() | 1);
    }
}

static void event(const game_event *ev, void *user)
{
    (void)user;
    switch (ev->type) {
    case GAME_EV_QUIT:
        game_quit();
        break;
    case GAME_EV_EXPOSE:
        redraw_all();
        a.help_todo = 2;
        pick_expose();
        break;
    case GAME_EV_KEY_UP: {
        int k = ch8k_pad(ev->key);
        if (k >= 0)
            a.keys &= (uint16_t)~(1u << k);
        break;
    }
    case GAME_EV_KEY_DOWN: {
        if (a.picking) {
            list_key(ev->key);
            break;
        }
        if (a.help) {                              // any key closes the help and resumes
            a.help = false;
            a.paused = a.was_paused;
            a.keys = 0;
            redraw_all();
            break;
        }
        int k = ch8k_pad(ev->key);
        if (ev->key == KEY_F1) {
            a.was_paused = a.paused;
            a.paused = true;
            a.help = true;
            a.help_todo = 2;
            a.keys = 0;
        } else if (k >= 0) {
            a.keys |= (uint16_t)(1u << k);
        } else if (ev->key == GAME_KEY_ESCAPE) {
            if (a.from_list) {
                a.picking = true;
                a.keys = 0;
                pick_expose();
            } else {
                game_quit();
            }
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
    if (a.picking)
        snprintf(title, sizeof title, "CHIP-8");
    else
        snprintf(title, sizeof title, "CHIP-8: %.40s", a.name);
    if (game_open(title, 0) < 0) {
        fprintf(stderr, "chip8: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    a.sfx = -1;
    if (!a.picking)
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
    int frames = -1;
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
                cli.mode = ci_mode_named(v);
                if (cli.mode < 0) { usage(); return 2; }
            } else if (o[1] == 'q') {
                cli.quirks = v;
            } else {
                long n = strtol(v, &end, 10);
                if (*v == '\0' || *end != '\0' || n < (o[1] == 's' ? 1 : 0) || n > (o[1] == 's' ? CI_IPF_MAX : 1000000)) {
                    usage();
                    return 2;
                }
                if (o[1] == 's') cli.ipf = (int)n; else frames = (int)n;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (i < argc - 1 || (i == argc && frames >= 0)) {
        usage();
        return 2;
    }
    if (cli.quirks != NULL) {                           // fail now, not at the first game
        unsigned q = 0;
        char msg[64];
        if (ci_apply_quirks(cli.quirks, &q, msg, sizeof msg) != NULL) {
            fprintf(stderr, "chip8: -q: %s\n", msg);
            return 2;
        }
    }
    const char *target = i < argc ? argv[i] : ROM_DIR;
    struct stat st;
    if (i == argc || (stat(target, &st) == 0 && S_ISDIR(st.st_mode))) {
        if (frames >= 0) {
            usage();
            return 2;
        }
        if (!pick_open(target))
            return 1;
        a.picking = true;
        return run_window(verbose);
    }
    ci_entry idx;
    if (!configure(target, index_line(target, &idx) ? &idx : NULL))
        return 1;
    return frames >= 0 ? run_headless(frames) : run_window(verbose);
}
