// synth: a window that plays the kernel synthesizer (ace_synth_*) from the
// keyboard (task 11.9b): a waveform, a level and an ADSR envelope, notes on the
// computer keys (tracker layout, see synth_keys.c) and an on-screen piano that
// lights the held notes and can be clicked. Needs the window manager.
//
//   synth            no arguments
//
// Key-ups reach only the focused widget, so the piano keeps the keyboard: the
// sliders and the waveform drop-down are not focusable (they work by mouse),
// and notes play wherever you click. When the window loses the keyboard every
// held note is released. Esc refocuses the piano.
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <ace/audio.h>

#include "synth_keys.h"
#include "ui.h"

#define HID_PGUP 0x4B
#define HID_PGDN 0x4E

#define OCTAVE_MIN 1
#define OCTAVE_MAX 7
#define OCTAVE_START 4

#define MARGIN 8
#define WHITE_KEYS 15
#define WHITE_W 22
#define WHITE_H 100
#define BLACK_W 14
#define BLACK_H 62
#define PIANO_W (WHITE_KEYS * WHITE_W)

#define MAX_HELD 8       // six keys of the keyboard's rollover and the mouse
#define MOUSE_HID (-1)   // the held-table id of the note the mouse plays

// The patch: one for all notes, applied to the notes started after a change.
enum { S_LEVEL, S_ATTACK, S_DECAY, S_SUSTAIN, S_RELEASE, SLIDERS };

static const struct {
    const char *name, *unit;
    bool time;       // the position maps to ms through synth_slider_ms
    int initial;
} SLIDER_DEF[SLIDERS] = {
    [S_LEVEL] = { "Level", "", false, 50 },
    [S_ATTACK] = { "Attack", "ms", true, 2 },
    [S_DECAY] = { "Decay", "ms", true, 10 },
    [S_SUSTAIN] = { "Sustain", "%", false, 50 },
    [S_RELEASE] = { "Release", "ms", true, 17 },
};

static const char *const WAVES[] = { "Square", "Sine", "Triangle", "Noise" };   // ACE_SYNTH_* order

typedef struct {
    int hid, handle, note;
} held_note;

static struct {
    int wave;
    int pos[SLIDERS];
    int octave;
    held_note held[MAX_HELD];
    int nheld;
    ui_widget *piano, *octave_label, *status;
    ui_widget *labels[SLIDERS];
} app;

// ---- Piano geometry ----------------------------------------------------------------

// White key index of each note of an octave, or -1 for a black one.
static const int WHITE_INDEX[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };

static bool is_black(int note)
{
    return WHITE_INDEX[note % 12] < 0;
}

static int white_of(int note)
{
    return (note / 12) * 7 + WHITE_INDEX[note % 12];
}

// A black key sits across the line between its two white neighbors.
static int black_x(int note)
{
    return (white_of(note - 1) + 1) * WHITE_W - BLACK_W / 2;
}

// The note under a point of the piano, or -1; black keys win where they overlap.
static int note_at(int x, int y)
{
    if (x < 0 || y < 0 || x >= PIANO_W || y >= WHITE_H)
        return -1;
    if (y < BLACK_H) {
        for (int n = 1; n < SYNTH_KEYS; n++)
            if (is_black(n) && x >= black_x(n) && x < black_x(n) + BLACK_W)
                return n;
    }
    int white = x / WHITE_W;
    for (int n = 0; n < SYNTH_KEYS; n++)
        if (!is_black(n) && white_of(n) == white)
            return n;
    return -1;
}

static bool lit(int note)
{
    for (int i = 0; i < app.nheld; i++)
        if (app.held[i].note == note)
            return true;
    return false;
}

static void paint_piano(ui_widget *w)
{
    int edge = ui_color(UI_COLOR_EDGE);
    for (int n = 0; n < SYNTH_KEYS; n++) {
        if (is_black(n))
            continue;
        int x = white_of(n) * WHITE_W;
        ui_draw_rect(w, x, 0, WHITE_W, WHITE_H,
                     ui_color(lit(n) ? UI_COLOR_HIGHLIGHT : UI_COLOR_FIELD), true);
        ui_draw_rect(w, x, 0, WHITE_W, WHITE_H, edge, false);
    }
    for (int n = 0; n < SYNTH_KEYS; n++) {
        if (!is_black(n))
            continue;
        ui_draw_rect(w, black_x(n), 0, BLACK_W, BLACK_H,
                     ui_color(lit(n) ? UI_COLOR_HIGHLIGHT : UI_COLOR_TEXT), true);
        ui_draw_rect(w, black_x(n), 0, BLACK_W, BLACK_H, edge, false);
    }
    // The key of the computer keyboard on each key of the piano.
    int fh = ui_font_height(w);
    for (int n = 0; n < SYNTH_KEYS; n++) {
        char s[2] = { synth_note_letter(n), '\0' };
        int tw = ui_text_width(w, s);
        if (is_black(n))
            ui_draw_text(w, black_x(n) + (BLACK_W - tw) / 2, BLACK_H - fh - 4, s,
                         ui_color(lit(n) ? UI_COLOR_HIGHLIGHT_TEXT : UI_COLOR_FIELD), -1);
        else
            ui_draw_text(w, white_of(n) * WHITE_W + (WHITE_W - tw) / 2, WHITE_H - fh - 20, s,
                         ui_color(lit(n) ? UI_COLOR_HIGHLIGHT_TEXT : UI_COLOR_FIELD_TEXT), -1);
    }
    if (ui_widget_has_focus(w))
        ui_draw_focus(w, 0, WHITE_H - 14, PIANO_W, 14);
}

// ---- Status -------------------------------------------------------------------------

static void show_status(const char *what)
{
    char s[64] = "";
    if (what != NULL)
        snprintf(s, sizeof s, "%s: %s", what, strerror(errno));
    ui_widget_set_text(app.status, s);
}

// ---- Notes --------------------------------------------------------------------------

static ace_adsr_t envelope(void)
{
    return (ace_adsr_t){ .attack_ms = (uint16_t)synth_slider_ms(app.pos[S_ATTACK]),
                         .decay_ms = (uint16_t)synth_slider_ms(app.pos[S_DECAY]),
                         .release_ms = (uint16_t)synth_slider_ms(app.pos[S_RELEASE]),
                         .sustain = (uint8_t)app.pos[S_SUSTAIN] };
}

static int find_held(int hid)
{
    for (int i = 0; i < app.nheld; i++)
        if (app.held[i].hid == hid)
            return i;
    return -1;
}

static void note_on(int hid, int note)
{
    if (find_held(hid) >= 0)
        return;     // the WM's auto-repeat: the note is already playing
    if (app.nheld == MAX_HELD)
        return;
    ace_adsr_t env = envelope();
    int h = ace_synth_play(ACE_SYNTH_HIGH, app.wave, &env, synth_note_hz(app.octave, note),
                           app.pos[S_LEVEL]);
    if (h < 0) {
        show_status("play");
        return;
    }
    show_status(NULL);
    app.held[app.nheld++] = (held_note){ hid, h, note };
    ui_widget_invalidate(app.piano);
}

static void note_off(int hid)
{
    int i = find_held(hid);
    if (i < 0)
        return;
    // ESTALE: the note ended by itself or its channel was stolen.
    if (ace_synth_release(app.held[i].handle) < 0 && errno != ESTALE)
        show_status("release");
    app.held[i] = app.held[--app.nheld];
    ui_widget_invalidate(app.piano);
}

static void release_all(void)
{
    while (app.nheld > 0)
        note_off(app.held[0].hid);
}

// ---- Octave and labels ----------------------------------------------------------------

static void show_octave(void)
{
    char s[40];
    snprintf(s, sizeof s, "Octave %d (C%d-C%d)", app.octave, app.octave, app.octave + 2);
    ui_widget_set_text(app.octave_label, s);
}

static void show_slider(int i)
{
    char s[48];
    int v = SLIDER_DEF[i].time ? synth_slider_ms(app.pos[i]) : app.pos[i];
    snprintf(s, sizeof s, "%s %d%s%s", SLIDER_DEF[i].name, v, SLIDER_DEF[i].unit[0] ? " " : "",
             SLIDER_DEF[i].unit);
    ui_widget_set_text(app.labels[i], s);
}

static void on_slider(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    int i = (int)(intptr_t)user;
    app.pos[i] = ui_slider_value(w);
    show_slider(i);
}

static void on_wave(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    int sel = ui_list_selected(w);
    if (sel >= 0)
        app.wave = sel;
}

static void change_octave(int delta)
{
    int o = app.octave + delta;
    if (o < OCTAVE_MIN || o > OCTAVE_MAX)
        return;
    app.octave = o;     // held notes keep the pitch they started with
    show_octave();
}

// ---- The piano widget ----------------------------------------------------------------

static int piano_key(ui_widget *w, const ui_key *k)
{
    (void)w;
    if (k->mods & (UI_MOD_CTRL | UI_MOD_ALT))
        return 0;
    if (k->hid == HID_PGUP || k->hid == HID_PGDN) {
        change_octave(k->hid == HID_PGUP ? 1 : -1);
        return 1;
    }
    int note = synth_key_note(k->hid);
    if (note < 0)
        return 0;
    note_on(k->hid, note);
    return 1;
}

static int piano_proc(ui_widget *w, int msg, void *arg)
{
    switch (msg) {
    case UI_MSG_PAINT:
        paint_piano(w);
        return 1;
    case UI_MSG_KEY_DOWN:
        if (piano_key(w, arg))
            return 1;
        break;
    case UI_MSG_KEY_UP:
        if (synth_key_note(((ui_key *)arg)->hid) < 0)
            break;
        note_off(((ui_key *)arg)->hid);
        return 1;
    case UI_MSG_DEFAULT_KEY:    // Esc anywhere in the window
        ui_widget_focus(w);
        return 1;
    case UI_MSG_MOUSE_DOWN: {
        ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT)
            return 0;
        ui_widget_focus(w);
        int note = note_at(m->x, m->y);
        if (note >= 0) {
            note_off(MOUSE_HID);
            note_on(MOUSE_HID, note);
        }
        return 1;
    }
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        note_off(MOUSE_HID);
        return 1;
    case UI_MSG_FOCUS_IN:
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
        release_all();      // the key-ups would go to another widget
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_DESTROY:
        release_all();
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- Window ---------------------------------------------------------------------------

static void on_focus(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    if (!*(bool *)arg)
        release_all();      // the window lost the keyboard
}

static bool build(void)
{
    const int label_w = 120, slider_x = MARGIN + label_w + 4, row = 26;
    int width = MARGIN * 2 + PIANO_W;
    int piano_y = 52 + SLIDERS * row + 8;
    ui_window *win = ui_window_new("Synthesizer", width, piano_y + WHITE_H + 28, 0);
    if (win == NULL)
        return false;

    ui_label_new(win, MARGIN, MARGIN + 4, 60, 0, "Waveform");
    ui_widget *wave = ui_dropdown_new(win, MARGIN + 66, MARGIN, 100, 0);
    for (size_t i = 0; wave != NULL && i < sizeof WAVES / sizeof WAVES[0]; i++)
        ui_list_add(wave, WAVES[i], (intptr_t)i);
    if (wave != NULL) {
        ui_widget_set_flags(wave, 0);   // not focusable: the piano keeps the keyboard
        ui_list_select(wave, app.wave, true);
        ui_on(wave, UI_CHANGED, on_wave, NULL);
    }
    app.octave_label = ui_label_new(win, MARGIN + 190, MARGIN + 4, 150, 0, "");

    for (int i = 0; i < SLIDERS; i++) {
        int y = 44 + i * row;
        app.labels[i] = ui_label_new(win, MARGIN, y + 4, label_w, 0, "");
        ui_widget *s = ui_slider_new(win, slider_x, y, width - slider_x - MARGIN, 22);
        if (s == NULL || app.labels[i] == NULL)
            return false;
        ui_widget_set_flags(s, 0);   // not focusable: the piano keeps the keyboard
        ui_slider_set_range(s, 0, 100);
        ui_slider_set(s, app.pos[i]);
        ui_on(s, UI_CHANGED, on_slider, (void *)(intptr_t)i);
        show_slider(i);
    }

    app.piano = ui_widget_new(win, piano_proc, MARGIN, piano_y, PIANO_W, WHITE_H, 0);
    app.status = ui_label_new(win, MARGIN, piano_y + WHITE_H + 8, width - 2 * MARGIN, 0, "");
    if (app.piano == NULL || app.status == NULL || app.octave_label == NULL)
        return false;
    ui_widget_set_flags(app.piano, UI_FOCUSABLE);
    ui_window_set_cancel(win, app.piano);
    ui_on(win, UI_FOCUS, on_focus, NULL);
    show_octave();
    ui_widget_focus(app.piano);
    return true;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: synth\n");
        return 2;
    }
    app.octave = OCTAVE_START;
    app.wave = ACE_SYNTH_SQUARE;
    for (int i = 0; i < SLIDERS; i++)
        app.pos[i] = SLIDER_DEF[i].initial;
    if (ui_init() < 0) {
        fprintf(stderr, "synth: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    int status = 1;
    if (build())
        status = ui_run() < 0 ? 1 : 0;
    else
        fprintf(stderr, "synth: can't build the window: %s\n", strerror(errno));
    ui_exit();
    return status;
}
