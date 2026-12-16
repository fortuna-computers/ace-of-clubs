// player: the music player window (task 11.10c1). One custom widget draws
// the whole window (a dark LCD, a seek bar, transport buttons and a volume
// ramp) with fixed palette colors, whatever the theme. Playback feeds an
// ace_pcm_open stream from the WAV reader whenever the kernel says the
// stream has room; a second timer draws a 16-bar spectrum of what is
// audible now. See .claude/modules/apps/player.md.
//
//   player [file]
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <ace/audio.h>

#include "play_core.h"
#include "player_core.h"
#include "player_fft.h"
#include "ui.h"
#include "audiofile.h"

// Palette indices (fortuna.pal): see the plan's palette.
enum { C_BLACK = 0, C_DIM = 2, C_MID = 4, C_BRIGHT = 6, C_RED = 8, C_YELLOW = 14 };

enum { W = 280, H = 116, FONT = 4 };
enum { LCD_X = 4, LCD_Y = 4, LCD_W = 272, LCD_H = 56 };
enum { TIME_X = 20, TIME_Y = 8, TIME_W = 90, TIME_H = 28 };
enum { TITLE_X = 116, TITLE_Y = 8, TITLE_W = 156, TITLE_CHARS = 26 };
enum { FMT_X = 116, FMT_Y = 22 };
enum { SPEC_X = 116, SPEC_Y = 34, SPEC_W = 158, SPEC_H = 24, BAR_W = 8, BAR_PITCH = 10 };
enum { SEEK_X = 4, SEEK_Y = 66, SEEK_W = 272, SEEK_H = 6 };
enum { BTN_X = 4, BTN_Y = 80, BTN_W = 26, BTN_H = 20, BTN_PITCH = 28, BTN_N = 6 };
enum { VOL_X = 184, VOL_Y = 84, VOL_W = 92, VOL_H = 12, VOL_CELLS = 10 };
enum { TICK_MS = 250, CHUNK_FRAMES = 1024, RING_FRAMES = 8192, OUT_RATE = 44100, MAX_LIST = 256,
       SPEC_MS = 66, PEAK_HOLD_TICKS = 8, MONO_RING = 16384 };

enum { BTN_PREV, BTN_PLAY, BTN_PAUSE, BTN_STOP, BTN_NEXT, BTN_EJECT };
enum { ST_STOPPED, ST_PLAYING, ST_PAUSED };
enum { HID_N = 0x11, HID_O = 0x12, HID_P = 0x13, HID_S = 0x16, HID_SPACE = 0x2c, HID_RIGHT = 0x4f,
       HID_LEFT = 0x50, HID_DOWN = 0x51, HID_UP = 0x52 };

static struct {
    ui_window *win;
    ui_widget *face;

    char path[256];            // the loaded file, "" when none
    char title[128];           // its name without ".wav"/".mp3"/".mod"/".xm", ASCII only
    af_t *wav;
    af_info_t info;
    const char *msg;           // replaces the format line until the next file plays
    int state;
    bool remaining;            // the time shows what is left

    int pcm;                   // the stream's fd, -1 when closed
    int watch, timer, spec_timer;
    int16_t buf[CHUNK_FRAMES * 2];
    size_t have, off;          // frames read into buf; bytes of buf already written
    // The last fed frames as mono, by file frame number mod MONO_RING: the spectrum
    // reads the 256 that end at the position.
    int16_t mono[MONO_RING];
    uint8_t bars[PL_BARS], peaks[PL_BARS], hold[PL_BARS];   // levels 0..PL_CELLS
    uint8_t shown_bars[PL_BARS], shown_peaks[PL_BARS];
    uint32_t lag;              // the stream's depth in input frames while it may hold audio

    unsigned step;             // the title scroll
    int pressed;               // button held down, -1 none
    bool seeking;              // dragging the seek bar
    int seek_x;
    bool vol_drag;
    int volume;                // -1: no audio

    char **names;              // the folder's entries; list[] points into them
    int nnames;
    const char *list[MAX_LIST];
    int nlist, cur;

    // What the last paint showed, so the timer repaints only what changed.
    unsigned shown_sec, shown_step;
    int shown_thumb;
} app = { .pcm = -1, .watch = -1, .timer = -1, .spec_timer = -1, .pressed = -1, .cur = -1 };

// ---- Playback ----------------------------------------------------------------

static size_t frame_bytes(void) { return (size_t)app.info.channels * 2; }

// The frames handed to the stream so far (the read position minus what buf still holds).
static uint32_t fed(void)
{
    if (!app.wav)
        return 0;
    uint32_t held = (uint32_t)((app.have * frame_bytes() - app.off) / frame_bytes());
    uint32_t t = af_tell(app.wav);
    return t > held ? t - held : 0;
}

// What is audible now: what was fed, less the stream's queue.
static uint32_t position(void)
{
    uint32_t f = fed();
    return f > app.lag ? f - app.lag : 0;
}

static void redraw(void) { ui_widget_invalidate(app.face); }

static void drop_stream(void)
{
    if (app.watch >= 0)
        ui_unwatch_fd(app.watch);
    app.watch = -1;
    if (app.pcm >= 0)
        close(app.pcm);            // what is queued plays out
    app.pcm = -1;
}

static void rewind_file(void)
{
    app.have = app.off = 0;
    if (app.wav)
        af_seek(app.wav, 0);
    app.lag = 0;
    memset(app.mono, 0, sizeof app.mono);
}

static void stop(void)
{
    drop_stream();
    rewind_file();
    app.state = ST_STOPPED;
    redraw();
}

static void unload(void)
{
    stop();
    if (app.wav)
        af_close(app.wav);
    app.wav = NULL;
    memset(&app.info, 0, sizeof app.info);
}

static bool next_track(bool auto_advance);

// Keeps frames [from, to) of buf as mono, in the ring slot of their file frame.
static void push_mono(size_t from, size_t to)
{
    int ch = app.info.channels;
    uint32_t base = af_tell(app.wav) - (uint32_t)app.have;
    for (size_t i = from; i < to; i++) {
        int l = app.buf[i * ch], r = ch > 1 ? app.buf[i * ch + 1] : l;
        app.mono[(base + i) % MONO_RING] = (int16_t)((l + r) / 2);
    }
}

static void spec_cb(int id, void *user);

static void spec_timer_on(void)
{
    if (app.spec_timer < 0)
        app.spec_timer = ui_timer(SPEC_MS, true, spec_cb, NULL);
}

static void feed_cb(int fd, short revents, void *user)
{
    (void)revents; (void)user;
    size_t fb = frame_bytes();
    for (;;) {
        if (app.off >= app.have * fb) {
            long n = af_read(app.wav, app.buf, CHUNK_FRAMES);
            if (n < 0) {
                app.msg = "READ ERROR";
                stop();
                return;
            }
            if (n == 0) {                      // end of the file: the next one, or stop
                if (!next_track(true))
                    stop();
                return;
            }
            app.have = (size_t)n;
            app.off = 0;
        }
        ssize_t w = write(fd, (char *)app.buf + app.off, app.have * fb - app.off);
        if (w < 0) {
            if (errno != EAGAIN && errno != EINTR) {
                app.msg = "AUDIO ERROR";
                stop();
            }
            return;
        }
        push_mono(app.off / fb, (app.off + (size_t)w) / fb);
        app.off += (size_t)w;
    }
}

static void start(void)
{
    if (!app.wav || app.state == ST_PLAYING)
        return;
    if (app.state == ST_PAUSED) {
        app.watch = ui_watch_fd(app.pcm, POLLOUT, feed_cb, NULL);
        app.state = ST_PLAYING;
        spec_timer_on();
        redraw();
        return;
    }
    if (app.info.frames && fed() >= app.info.frames)
        rewind_file();
    int fd = ace_pcm_open(app.info.rate, 16, app.info.channels);
    if (fd < 0) {
        app.msg = errno == EBUSY ? "AUDIO BUSY" : errno == ENODEV ? "NO AUDIO" : "AUDIO ERROR";
        redraw();
        return;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    app.pcm = fd;
    app.msg = NULL;
    app.lag = (uint32_t)((uint64_t)RING_FRAMES * app.info.rate / OUT_RATE);
    app.watch = ui_watch_fd(fd, POLLOUT, feed_cb, NULL);
    app.state = ST_PLAYING;
    spec_timer_on();
    redraw();
}

static void pause_toggle(void)
{
    if (app.state == ST_PLAYING) {
        ui_unwatch_fd(app.watch);        // the stream plays out what it holds: the pause lags
        app.watch = -1;
        app.state = ST_PAUSED;
        redraw();
    } else if (app.state == ST_PAUSED) {
        start();
    }
}

static void seek_to(uint32_t frame)
{
    if (!app.wav)
        return;
    if (frame > app.info.frames)
        frame = app.info.frames;
    af_seek(app.wav, frame);
    app.have = app.off = 0;
    memset(app.mono, 0, sizeof app.mono);
    if (app.state != ST_PLAYING)
        app.lag = 0;
    redraw();
}

static void seek_by(int seconds)
{
    if (app.wav)
        seek_to(play_seek_target(position(), seconds, app.info.rate, app.info.frames));
}

// ---- Files and the folder playlist -----------------------------------------------

static void set_title(const char *path)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t n = strlen(base);
    if (n > 4 && (strcasecmp(base + n - 4, ".wav") == 0 || strcasecmp(base + n - 4, ".mp3") == 0 ||
                  strcasecmp(base + n - 4, ".mod") == 0))
        n -= 4;
    else if (n > 3 && strcasecmp(base + n - 3, ".xm") == 0)
        n -= 3;
    if (n >= sizeof app.title)
        n = sizeof app.title - 1;
    for (size_t i = 0; i < n; i++)
        app.title[i] = (unsigned char)base[i] >= 0x20 && (unsigned char)base[i] < 0x7f ? base[i] : '?';
    app.title[n] = 0;
    app.step = 0;
}

static void free_names(void)
{
    for (int i = 0; i < app.nnames; i++)
        free(app.names[i]);
    free(app.names);
    app.names = NULL;
    app.nnames = app.nlist = 0;
    app.cur = -1;
}

// The .wav, .mp3, .mod and .xm files of path's folder, sorted, and where path is among them.
static void read_folder(const char *path)
{
    free_names();
    char dir[256];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash)
        return;
    if (slash == dir)
        slash[1] = 0;
    else
        *slash = 0;
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && app.nnames < 4 * MAX_LIST) {
        char **grown = realloc(app.names, (size_t)(app.nnames + 1) * sizeof *grown);
        if (!grown)
            break;
        app.names = grown;
        char *copy = strdup(e->d_name);
        if (!copy)
            break;
        app.names[app.nnames++] = copy;
    }
    closedir(d);
    const char *base = strrchr(path, '/') + 1;
    app.nlist = pl_playlist((const char **)app.names, app.nnames, base, app.list, MAX_LIST, &app.cur);
}

// Opens path for playing (the previous file is closed). On failure the message line says why.
static bool load(const char *path)
{
    unload();
    app.msg = NULL;
    snprintf(app.path, sizeof app.path, "%s", path);
    set_title(path);
    app.wav = af_open(path, &app.info);
    if (!app.wav) {
        app.msg = errno == EINVAL ? "NOT AUDIO" : errno == ENOTSUP ? "UNSUPPORTED" : "CAN'T READ";
        memset(&app.info, 0, sizeof app.info);
    }
    read_folder(path);
    redraw();
    return app.wav != NULL;
}

// The playlist's file at index i, loaded.
static bool load_index(int i)
{
    char path[256];
    snprintf(path, sizeof path, "%s", app.path);
    char *slash = strrchr(path, '/');
    if (!slash)
        return false;
    slash[1] = 0;
    size_t room = sizeof path - strlen(path);
    if (strlen(app.list[i]) >= room)
        return false;
    strcat(path, app.list[i]);
    return load(path);
}

// To the next file of the folder, playing it when the player was playing (or advancing by itself).
// A file that fails is skipped only when advancing by itself. False: no next one.
static bool next_track(bool auto_advance)
{
    bool was_playing = app.state != ST_STOPPED;
    for (int i = app.cur + 1; app.cur >= 0 && i < app.nlist; i++) {
        if (load_index(i)) {
            if (was_playing || auto_advance)
                start();
            return true;
        }
        if (!auto_advance)
            return true;                   // stay on the broken file: the user sees why
    }
    return false;
}

static void prev_track(void)
{
    if (!app.wav || pl_prev_restarts(position(), app.info.rate) || app.cur <= 0) {
        seek_to(0);
        return;
    }
    bool was_playing = app.state != ST_STOPPED;
    if (load_index(app.cur - 1) && was_playing)
        start();
}

static void open_dialog(void)
{
    char path[256];
    snprintf(path, sizeof path, "%s", app.path[0] ? app.path : "/sd");
    if (ui_file_dialog_run(app.win, UI_FILE_OPEN, "Open", "Audio files|*.wav;*.WAV;*.mp3;*.MP3;*.mod;*.MOD;*.xm;*.XM|All files|*", path,
                           sizeof path) != UI_ID_OK)
        return;
    if (load(path))
        start();
}

// ---- Volume ----------------------------------------------------------------------

static void refresh_volume(void)
{
    int v = ace_audio_volume();
    if (v != app.volume) {
        app.volume = v;
        redraw();
    }
}

static void set_volume(int v)
{
    if (app.volume < 0)
        return;
    v = ((v + 2) / 5) * 5;
    v = v < 0 ? 0 : v > 100 ? 100 : v;
    if (v != app.volume && ace_audio_set_volume(v) == 0)
        app.volume = v;
    redraw();
}

static void volume_at(int x)
{
    set_volume((x - VOL_X) * 100 / VOL_W);
}

// ---- Drawing ---------------------------------------------------------------------

static bool hits(const ui_paint *p, int x, int y, int w, int h)
{
    return x < p->x + p->w && x + w > p->x && y < p->y + p->h && y + h > p->y;
}

static void draw_digit(ui_widget *w, int x, int y, char c)
{
    uint8_t lit = pl_segments(c);
    static const struct { int dx, dy, w, h; } seg[7] = {
        { 2, 0, 10, 3 }, { 11, 2, 3, 10 }, { 11, 13, 3, 10 }, { 2, 23, 10, 3 },
        { 0, 13, 3, 10 }, { 0, 2, 3, 10 }, { 2, 11, 10, 3 },
    };
    for (int i = 0; i < 7; i++)
        ui_draw_rect(w, x + seg[i].dx, y + seg[i].dy, seg[i].w, seg[i].h, lit >> i & 1 ? C_BRIGHT : C_DIM,
                     true);
}

static void draw_time(ui_widget *w)
{
    uint32_t pos = position(), total = app.info.frames;
    uint32_t sec = app.info.rate ? (app.remaining ? (total > pos ? total - pos : 0) : pos) / app.info.rate : 0;
    uint32_t min = sec / 60 > 99 ? 99 : sec / 60;
    sec = sec / 60 > 99 ? 59 : sec % 60;
    ui_draw_rect(w, TIME_X, TIME_Y + 12, 10, 3, app.remaining ? C_BRIGHT : C_DIM, true);   // the "-"
    draw_digit(w, 34, TIME_Y, min >= 10 ? '0' + (char)(min / 10) : ' ');
    draw_digit(w, 52, TIME_Y, '0' + (char)(min % 10));
    ui_draw_rect(w, 69, TIME_Y + 7, 3, 3, C_BRIGHT, true);
    ui_draw_rect(w, 69, TIME_Y + 17, 3, 3, C_BRIGHT, true);
    draw_digit(w, 76, TIME_Y, '0' + (char)(sec / 10));
    draw_digit(w, 94, TIME_Y, '0' + (char)(sec % 10));
}

static void draw_state_icon(ui_widget *w)
{
    int x = 8, y = 8;
    ui_draw_rect(w, x, y, 7, 7, C_BLACK, true);
    if (app.state == ST_PLAYING) {
        for (int i = 0; i < 7; i++)
            ui_draw_line(w, x, y + i, x + (i <= 3 ? i : 6 - i), y + i, C_BRIGHT);
    } else if (app.state == ST_PAUSED) {
        ui_draw_rect(w, x, y, 2, 7, C_BRIGHT, true);
        ui_draw_rect(w, x + 5, y, 2, 7, C_BRIGHT, true);
    } else {
        ui_draw_rect(w, x, y, 7, 7, C_BRIGHT, true);
    }
}

static void draw_text_area(ui_widget *w)
{
    char shown[TITLE_CHARS + 1];
    ui_draw_rect(w, TITLE_X, TITLE_Y, TITLE_W, 12, C_BLACK, true);
    pl_title_window(app.title, TITLE_CHARS, app.step, shown, sizeof shown);
    ui_draw_text(w, TITLE_X, TITLE_Y, shown[0] ? shown : "No file", C_BRIGHT, -1);
    ui_draw_rect(w, FMT_X, FMT_Y, TITLE_W, 12, C_BLACK, true);
    if (app.msg) {
        ui_draw_text(w, FMT_X, FMT_Y, app.msg, C_RED, -1);
    } else if (app.wav) {
        char bits[8], line[48];
        const char *chan = app.info.src_channels == 1 ? "mono" : "stereo";
        if (app.info.type == AF_MOD || app.info.type == AF_XM)
            snprintf(line, sizeof line, "%u.%ukHz %s %dch", (unsigned)app.info.rate / 1000, (unsigned)app.info.rate % 1000 / 100,
                     app.info.type == AF_XM ? "XM" : "MOD", app.info.mod_channels);
        else if (app.info.type == AF_MP3)
            snprintf(line, sizeof line, "%u.%ukHz %dkbps %s", (unsigned)app.info.rate / 1000, (unsigned)app.info.rate % 1000 / 100, app.info.kbps, chan);
        else {
            snprintf(bits, sizeof bits, "%dbit", app.info.src_bits);
            snprintf(line, sizeof line, "%uHz %s %s", (unsigned)app.info.rate,
                     app.info.src_float ? "float" : bits, chan);
        }
        ui_draw_text(w, FMT_X, FMT_Y, line, C_MID, -1);
    }
}

// Bar levels as stacked cells (3 px, 1 px gap): lit cells green, the top one yellow, the
// peak cap red when it floats above the bar.
static void draw_spectrum(ui_widget *w)
{
    ui_draw_rect(w, SPEC_X, SPEC_Y, SPEC_W, SPEC_H, C_BLACK, true);
    for (int b = 0; b < PL_BARS; b++) {
        int x = SPEC_X + b * BAR_PITCH;
        for (int c = 0; c < app.bars[b]; c++)
            ui_draw_rect(w, x, SPEC_Y + SPEC_H - 4 * c - 3, BAR_W, 3, c == app.bars[b] - 1 ? C_YELLOW : C_MID,
                         true);
        if (app.peaks[b] > app.bars[b])
            ui_draw_rect(w, x, SPEC_Y + SPEC_H - 4 * (app.peaks[b] - 1) - 3, BAR_W, 3, C_RED, true);
    }
    memcpy(app.shown_bars, app.bars, sizeof app.bars);
    memcpy(app.shown_peaks, app.peaks, sizeof app.peaks);
}

static void draw_seek(ui_widget *w)
{
    int x = app.seeking ? app.seek_x : pl_frame_to_x(position(), SEEK_W, app.info.frames);
    ui_draw_rect(w, SEEK_X, SEEK_Y, SEEK_W, SEEK_H, C_DIM, true);
    if (x > 0)
        ui_draw_rect(w, SEEK_X, SEEK_Y, x, SEEK_H, C_MID, true);
    if (app.wav)
        ui_draw_rect(w, SEEK_X + (x > SEEK_W - 3 ? SEEK_W - 3 : x), SEEK_Y - 1, 3, SEEK_H + 2, C_BRIGHT, true);
    app.shown_thumb = x;
}

static int iabs(int v) { return v < 0 ? -v : v; }

// A bar and a triangle for prev/next (dir -1 / +1), a triangle for play.
static void draw_skip(ui_widget *w, int cx, int cy, int dir)
{
    for (int i = -4; i <= 4; i++) {
        int len = 5 - iabs(i);
        if (dir > 0)
            ui_draw_line(w, cx - 4, cy + i, cx - 4 + len - 1, cy + i, C_BRIGHT);
        else
            ui_draw_line(w, cx + 3 - len + 1, cy + i, cx + 3, cy + i, C_BRIGHT);
    }
    ui_draw_rect(w, dir > 0 ? cx + 3 : cx - 4, cy - 4, 2, 9, C_BRIGHT, true);
}

static void draw_icon(ui_widget *w, int kind, int cx, int cy)
{
    switch (kind) {
    case BTN_PREV:
        draw_skip(w, cx, cy, -1);
        break;
    case BTN_NEXT:
        draw_skip(w, cx, cy, 1);
        break;
    case BTN_PLAY:
        for (int i = -4; i <= 4; i++) {
            int len = 8 - 2 * iabs(i);
            ui_draw_line(w, cx - 3, cy + i, cx - 3 + (len > 0 ? len : 1) - 1, cy + i, C_BRIGHT);
        }
        break;
    case BTN_PAUSE:
        ui_draw_rect(w, cx - 4, cy - 4, 3, 9, C_BRIGHT, true);
        ui_draw_rect(w, cx + 2, cy - 4, 3, 9, C_BRIGHT, true);
        break;
    case BTN_STOP:
        ui_draw_rect(w, cx - 4, cy - 4, 9, 9, C_BRIGHT, true);
        break;
    case BTN_EJECT:
        // A folder (the button opens a file): its tab, then the body with a
        // dark line where the lid opens.
        ui_draw_rect(w, cx - 5, cy - 4, 5, 2, C_BRIGHT, true);
        ui_draw_rect(w, cx - 5, cy - 2, 11, 8, C_BRIGHT, true);
        ui_draw_line(w, cx - 4, cy, cx + 4, cy, C_DIM);
        break;
    }
}

static void draw_buttons(ui_widget *w)
{
    for (int i = 0; i < BTN_N; i++) {
        int x = BTN_X + i * BTN_PITCH;
        bool down = app.pressed == i;
        ui_draw_rect(w, x, BTN_Y, BTN_W, BTN_H, down ? C_DIM : C_BLACK, true);
        ui_draw_rect(w, x, BTN_Y, BTN_W, BTN_H, C_MID, false);
        draw_icon(w, i, x + BTN_W / 2, BTN_Y + BTN_H / 2);
    }
}

static void draw_volume(ui_widget *w)
{
    int lit = app.volume < 0 ? 0 : (app.volume + 5) / 10;
    ui_draw_rect(w, VOL_X, VOL_Y - 2, VOL_W, VOL_H + 4, C_BLACK, true);
    for (int i = 0; i < VOL_CELLS; i++) {
        int h = 3 + i, x = VOL_X + i * VOL_W / VOL_CELLS;
        ui_draw_rect(w, x, VOL_Y + VOL_H - h, 7, h, i < lit ? C_BRIGHT : C_DIM, true);
    }
    char text[16];
    snprintf(text, sizeof text, app.volume < 0 ? "NO AUDIO" : "VOL %d", app.volume);
    ui_draw_rect(w, VOL_X, VOL_Y + VOL_H + 4, VOL_W, 10, C_BLACK, true);
    ui_draw_text(w, VOL_X, VOL_Y + VOL_H + 4, text, C_MID, -1);
}

static void paint(ui_widget *w, const ui_paint *p)
{
    ui_draw_rect(w, p->x, p->y, p->w, p->h, C_BLACK, true);
    if (hits(p, LCD_X, LCD_Y, LCD_W, SEEK_Y - LCD_Y)) {
        ui_draw_rect(w, LCD_X, LCD_Y, LCD_W, LCD_H, C_BLACK, true);
        ui_draw_rect(w, LCD_X, LCD_Y, LCD_W, LCD_H, C_DIM, false);
        if (hits(p, 8, 8, 7, 7))
            draw_state_icon(w);
        if (hits(p, TIME_X, TIME_Y, TIME_W, TIME_H))
            draw_time(w);
        if (hits(p, TITLE_X, TITLE_Y, TITLE_W, FMT_Y + 12 - TITLE_Y))
            draw_text_area(w);
        if (hits(p, SPEC_X, SPEC_Y, SPEC_W, SPEC_H))
            draw_spectrum(w);
    }
    if (hits(p, SEEK_X, SEEK_Y - 1, SEEK_W, SEEK_H + 2))
        draw_seek(w);
    if (hits(p, BTN_X, BTN_Y, BTN_N * BTN_PITCH, BTN_H))
        draw_buttons(w);
    if (hits(p, VOL_X, VOL_Y - 2, VOL_W, 32))
        draw_volume(w);
    app.shown_sec = position() / (app.info.rate ? app.info.rate : 1);
    app.shown_step = app.step;
}

// ---- Input -----------------------------------------------------------------------

static void do_button(int b)
{
    switch (b) {
    case BTN_PREV:  prev_track(); break;
    case BTN_PLAY:
        if (app.state == ST_PAUSED)
            pause_toggle();
        else if (!app.wav)
            open_dialog();
        else
            start();
        break;
    case BTN_PAUSE: pause_toggle(); break;
    case BTN_STOP:  stop(); break;
    case BTN_NEXT:  next_track(false); break;
    case BTN_EJECT: open_dialog(); break;
    }
}

static int button_at(int x, int y)
{
    if (y < BTN_Y || y >= BTN_Y + BTN_H || x < BTN_X)
        return -1;
    int i = (x - BTN_X) / BTN_PITCH;
    return i < BTN_N && (x - BTN_X) % BTN_PITCH < BTN_W ? i : -1;
}

static bool in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static void on_mouse_down(const ui_mouse *m)
{
    if (m->button != UI_BUTTON_LEFT)
        return;
    int b = button_at(m->x, m->y);
    if (b >= 0) {
        app.pressed = b;
        redraw();
    } else if (in_rect(m->x, m->y, SEEK_X, SEEK_Y - 4, SEEK_W, SEEK_H + 8) && app.wav) {
        app.seeking = true;
        app.seek_x = m->x - SEEK_X < 0 ? 0 : m->x - SEEK_X;
        redraw();
    } else if (in_rect(m->x, m->y, VOL_X, VOL_Y - 2, VOL_W, VOL_H + 4)) {
        app.vol_drag = true;
        volume_at(m->x);
    } else if (in_rect(m->x, m->y, TIME_X, TIME_Y, TIME_W, TIME_H)) {
        app.remaining = !app.remaining;
        redraw();
    }
}

static void on_mouse_move(const ui_mouse *m)
{
    if (app.seeking) {
        int x = m->x - SEEK_X;
        app.seek_x = x < 0 ? 0 : x >= SEEK_W ? SEEK_W - 1 : x;
        redraw();
    } else if (app.vol_drag) {
        volume_at(m->x);
    }
}

static void on_mouse_up(const ui_mouse *m)
{
    if (app.seeking) {
        app.seeking = false;
        seek_to(pl_x_to_frame(app.seek_x, SEEK_W, app.info.frames));
    }
    app.vol_drag = false;
    if (app.pressed >= 0) {
        int b = app.pressed;
        app.pressed = -1;
        redraw();
        if (m->inside && button_at(m->x, m->y) == b)
            do_button(b);
    }
}

static bool on_key(const ui_key *k)
{
    if ((k->mods & UI_MOD_CTRL) && k->hid == HID_O) {
        open_dialog();
        return true;
    }
    switch (k->hid) {
    case HID_SPACE: if (app.state == ST_STOPPED) start(); else pause_toggle(); return true;
    case HID_LEFT:  seek_by(-5); return true;
    case HID_RIGHT: seek_by(5); return true;
    case HID_UP:    set_volume(app.volume + 5); return true;
    case HID_DOWN:  set_volume(app.volume - 5); return true;
    case HID_N:     next_track(false); return true;
    case HID_P:     prev_track(); return true;
    case HID_S:     stop(); return true;
    }
    return false;
}

static int face_proc(ui_widget *w, int msg, void *arg)
{
    switch (msg) {
    case UI_MSG_PAINT:      paint(w, arg); return 1;
    case UI_MSG_MOUSE_DOWN: on_mouse_down(arg); return 1;
    case UI_MSG_MOUSE_MOVE: on_mouse_move(arg); return 1;
    case UI_MSG_MOUSE_UP:   on_mouse_up(arg); return 1;
    case UI_MSG_KEY_DOWN:
        if (on_key(arg))
            return 1;
        break;
    }
    return ui_default_proc(w, msg, arg);
}

// The 250 ms tick: scroll the title and move the clock and the seek thumb, repainting only what changed.
static void tick_cb(int id, void *user)
{
    (void)id; (void)user;
    if (app.state != ST_PLAYING || app.seeking)
        return;
    app.step++;
    ui_widget_invalidate_rect(app.face, TITLE_X, TITLE_Y, TITLE_W, 12);
    if (position() / (app.info.rate ? app.info.rate : 1) != app.shown_sec)
        ui_widget_invalidate_rect(app.face, 0, 0, W, SEEK_Y + SEEK_H + 2);
    else if (pl_frame_to_x(position(), SEEK_W, app.info.frames) != app.shown_thumb)
        ui_widget_invalidate_rect(app.face, SEEK_X, SEEK_Y - 1, SEEK_W, SEEK_H + 2);
}

// One spectrum step (every 66 ms while there is something to move): bars rise at once and
// fall a cell per step; a peak cap holds 0.5 s, then falls a cell per step. Only the
// spectrum is repainted, and only when a level changed.
static void spec_cb(int id, void *user)
{
    (void)user;
    uint8_t target[PL_BARS] = { 0 };
    if (app.state == ST_PLAYING && app.wav) {
        uint32_t pos = position();
        int16_t win[PL_FFT_N];
        for (int i = 0; i < PL_FFT_N; i++)    // the 256 frames that end at pos (zeros before the start)
            win[i] = pos + (uint32_t)i >= PL_FFT_N ? app.mono[(pos + (uint32_t)i - PL_FFT_N) % MONO_RING] : 0;
        pl_bars(win, target);
    }
    bool moving = false;
    for (int b = 0; b < PL_BARS; b++) {
        if (target[b] >= app.bars[b])
            app.bars[b] = target[b];
        else
            app.bars[b]--;
        if (app.bars[b] >= app.peaks[b]) {
            app.peaks[b] = app.bars[b];
            app.hold[b] = PEAK_HOLD_TICKS;
        } else if (app.hold[b] > 0) {
            app.hold[b]--;
        } else {
            app.peaks[b]--;
        }
        moving |= app.bars[b] || app.peaks[b];
    }
    if (memcmp(app.bars, app.shown_bars, sizeof app.bars) || memcmp(app.peaks, app.shown_peaks, sizeof app.peaks))
        ui_widget_invalidate_rect(app.face, SPEC_X, SPEC_Y, SPEC_W, SPEC_H);
    if (!moving && app.state != ST_PLAYING) {
        ui_timer_cancel(id);
        app.spec_timer = -1;
    }
}

static void focus_cb(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    if (*(bool *)arg)
        refresh_volume();     // the WM's volume bar may have moved it
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: player [file]\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "player: can't connect to the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.win = ui_window_new("Player", W, H, 0);
    if (!app.win) {
        fprintf(stderr, "player: can't create the window: %s\n", strerror(errno));
        return 1;
    }
    app.face = ui_widget_new(app.win, face_proc, 0, 0, W, H, 0);
    if (!app.face) {
        fprintf(stderr, "player: can't create the widget: %s\n", strerror(errno));
        return 1;
    }
    ui_widget_set_font(app.face, FONT);
    ui_widget_set_flags(app.face, UI_FOCUSABLE);
    ui_widget_focus(app.face);
    ui_on(app.win, UI_FOCUS, focus_cb, NULL);
    app.volume = ace_audio_volume();
    app.timer = ui_timer(TICK_MS, true, tick_cb, NULL);

    if (argc == 2 && load(argv[1]))
        start();
    int status = ui_run() < 0 ? 1 : 0;
    unload();
    free_names();
    ui_exit();
    return status;
}
