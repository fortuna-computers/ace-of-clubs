// i2cgui: the window version of `i2c` (task 10.2). Scan the bus, read and
// write device registers on <ace/i2c.h>. Needs the window manager.
//
//   i2cgui
//
// The scan runs on the UI thread (it takes a few ms; OPEN_QUESTIONS "I2C GUI
// scan on the UI thread"). Errors from the kernel only go to the status line.
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <ace/i2c.h>

#include "i2cgui_text.h"
#include "ui.h"

#define WIN_W 622          // fits the 640x480 screen with its frame (16.35)
#define WIN_H 330
#define MARGIN 8
#define LEFT_W 100
#define RIGHT_X (MARGIN + LEFT_W + MARGIN)
#define ROW_H 24
#define DEFAULT_COUNT "16"

static const struct { const char *name; uint32_t hz; } speeds[] = {
    { "10 kHz", 10000 }, { "100 kHz", 100000 }, { "400 kHz", 400000 },
};
#define N_SPEEDS ((int)(sizeof speeds / sizeof speeds[0]))
#define DEFAULT_SPEED 1

static struct {
    ui_window *win;
    ui_widget *list, *scan, *addr, *speed, *reg, *count, *read, *view, *bytes, *write, *wchanges, *status;
    uint8_t found[ACE_I2C_ADDR_MAX + 1];
    int nfound;
    // The last successful Read (10.3b): what Write changes uses.
    bool have_read;
    int raddr, rreg;              // rreg < 0: read without a register (view read-only)
    uint32_t rspeed;
    size_t rcount;
    uint8_t orig[ACE_I2C_LEN_MAX];
} app;

static void say(const char *text)
{
    ui_widget_set_text(app.status, text);
}

static void say_error(const char *what)
{
    char text[IG_TEXT_MAX];
    snprintf(text, sizeof text, "%s", what);
    say(text);
}

// The address field, checked: the address, or -1 with the status line set.
static int read_addr(void)
{
    long a;
    if (ig_number(ui_widget_text(app.addr), ACE_I2C_ADDR_MIN, ACE_I2C_ADDR_MAX, &a) != 0) {
        say_error("Address: 0x08 to 0x77.");
        return -1;
    }
    return (int)a;
}

static uint32_t read_speed(void)
{
    int sel = ui_list_selected(app.speed);
    return speeds[sel >= 0 && sel < N_SPEEDS ? sel : DEFAULT_SPEED].hz;
}

// Bytes of the view that differ from the last Read; -1 when the length changed.
static int pending(uint16_t *out)
{
    size_t n;
    const uint8_t *now = ui_hex_data(app.view, &n);
    if (!app.have_read || app.rreg < 0)
        return 0;
    if (n != app.rcount)
        return -1;
    return ig_changes(app.orig, now, n, out);
}

static void update_edit_state(void)
{
    uint16_t ch[ACE_I2C_LEN_MAX];
    char text[IG_TEXT_MAX];
    int n = pending(ch);
    ui_widget_enable(app.wchanges, n > 0);
    if (n < 0) {
        say("Length changed: press Read.");
    } else if (n > 0) {
        ig_changed_text(n, text, sizeof text);
        say(text);
    }
}

// True when it is fine to replace the view: no changes, or the user agrees.
static bool confirm_discard(void)
{
    uint16_t ch[ACE_I2C_LEN_MAX];
    int n = pending(ch);
    if (n == 0)
        return true;
    char text[IG_TEXT_MAX];
    if (n < 0)
        snprintf(text, sizeof text, "Discard the unwritten changes?");
    else
        ig_discard_text(n, text, sizeof text);
    return ui_message_box_run(app.win, "I2C", text, UI_MB_YES_NO | UI_MB_QUESTION) == UI_ID_YES;
}

// ---- Actions ----------------------------------------------------------------------

static void do_scan(void)
{
    char text[IG_TEXT_MAX];
    if (!confirm_discard())
        return;
    int n = ace_i2c_scan(app.found, sizeof app.found);
    ui_list_clear(app.list);
    app.nfound = 0;
    if (n < 0) {
        ig_scan_error_text(errno, text, sizeof text);
        say(text);
        return;
    }
    app.nfound = n < (int)sizeof app.found ? n : (int)sizeof app.found;
    for (int i = 0; i < app.nfound; i++) {
        ig_row(app.found[i], text, sizeof text);
        ui_list_add(app.list, text, app.found[i]);
    }
    ig_found_text(n, text, sizeof text);
    say(text);
}

static void do_read(void)
{
    int addr = read_addr();
    if (addr < 0)
        return;
    if (!confirm_discard())
        return;
    long reg = -1, count;
    const char *rtext = ui_widget_text(app.reg);
    bool has_reg = strspn(rtext, " ") != strlen(rtext);
    if (has_reg && ig_number(rtext, 0, 255, &reg) != 0) {
        say_error("Register: 0x00 to 0xff.");
        return;
    }
    if (ig_number(ui_widget_text(app.count), 1, ACE_I2C_LEN_MAX, &count) != 0) {
        say_error("Count: 1 to 1024.");
        return;
    }
    uint8_t buf[ACE_I2C_LEN_MAX], r = (uint8_t)reg;
    char text[IG_TEXT_MAX];
    uint32_t speed = read_speed();
    if (ace_i2c_transfer(addr, speed, &r, has_reg ? 1 : 0, buf, count) < 0) {
        ig_error_text(addr, errno, text, sizeof text);
        say(text);
        return;
    }
    ui_hex_set_data(app.view, buf, count);
    ui_hex_set_base(app.view, has_reg ? (size_t)reg : 0);
    ui_hex_set_readonly(app.view, !has_reg);
    ui_hex_set_insert(app.view, false);
    memcpy(app.orig, buf, count);
    app.have_read = true;
    app.raddr = addr;
    app.rreg = has_reg ? (int)reg : -1;
    app.rspeed = speed;
    app.rcount = count;
    ui_widget_enable(app.wchanges, false);
    ig_read_text((int)count, addr, has_reg ? (int)reg : -1, text, sizeof text);
    say(text);
}

static void do_write(void)
{
    int addr = read_addr();
    if (addr < 0)
        return;
    uint8_t bytes[ACE_I2C_LEN_MAX];
    char text[IG_TEXT_MAX], err[48];
    int n = ig_bytes(ui_widget_text(app.bytes), bytes, sizeof bytes, err, sizeof err);
    if (n < 0) {
        snprintf(text, sizeof text, "Bytes: %s.", err);
        say(text);
        return;
    }
    if (ace_i2c_transfer(addr, read_speed(), bytes, n, NULL, 0) < 0) {
        ig_error_text(addr, errno, text, sizeof text);
        say(text);
        return;
    }
    ig_write_text(n, addr, text, sizeof text);
    say(text);
}

// Writes each changed byte as its own transaction (register, value), then
// reads the range back; the read-back replaces the view whatever happened.
static void do_write_changes(void)
{
    uint16_t ch[ACE_I2C_LEN_MAX];
    int n = pending(ch);
    if (n <= 0)
        return;
    size_t len;
    uint8_t now[ACE_I2C_LEN_MAX];
    memcpy(now, ui_hex_data(app.view, &len), app.rcount);
    if (app.rreg + ch[n - 1] > 0xFF) {
        say("Register 0x100 and up can't be written (8-bit registers).");
        return;
    }
    char text[IG_TEXT_MAX];
    int done = 0, err = 0, failed_reg = 0;
    for (int i = 0; i < n; i++) {
        uint8_t pair[2] = { (uint8_t)(app.rreg + ch[i]), now[ch[i]] };
        if (ace_i2c_transfer(app.raddr, app.rspeed, pair, 2, NULL, 0) < 0) {
            err = errno;
            failed_reg = pair[0];
            break;
        }
        done++;
    }
    uint8_t back[ACE_I2C_LEN_MAX], r = (uint8_t)app.rreg;
    if (ace_i2c_transfer(app.raddr, app.rspeed, &r, 1, back, app.rcount) < 0) {
        int e = errno;
        ig_error_text(app.raddr, e, text, sizeof text);
        say(text);   // the view keeps the edits: Read or Write changes again
        return;
    }
    uint8_t bad[ACE_I2C_LEN_MAX];
    int nbad = 0;
    for (int i = 0; i < done; i++)
        if (back[ch[i]] != now[ch[i]])
            bad[nbad++] = (uint8_t)(app.rreg + ch[i]);
    ui_hex_set_data(app.view, back, app.rcount);
    memcpy(app.orig, back, app.rcount);
    ui_widget_enable(app.wchanges, false);
    if (err != 0)
        ig_stopped_text(failed_reg, err, text, sizeof text);
    else
        ig_wrote_text(done, bad, nbad, text, sizeof text);
    say(text);
}

// ---- Callbacks --------------------------------------------------------------------

static void on_scan(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_scan();
}

static void on_read(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_read();
}

static void on_write(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_write();
}

static void on_write_changes(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    do_write_changes();
}

static void on_view_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    update_edit_state();
}

static void on_view_cursor(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (ui_hex_insert(app.view))    // insert would change the length: overwrite only
        ui_hex_set_insert(app.view, false);
}

static void on_pick(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    int sel = ui_list_selected(app.list);
    if (sel < 0)
        return;
    char text[8];
    snprintf(text, sizeof text, "0x%02x", (unsigned)ui_list_data(app.list, sel));
    ui_widget_set_text(app.addr, text);
}

// ---- Main -------------------------------------------------------------------------

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "usage: i2cgui\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "i2cgui: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.win = ui_window_new("I2C", WIN_W, WIN_H, 0);
    if (app.win != NULL) {
        int rw = WIN_W - RIGHT_X - MARGIN;
        app.list = ui_list_new(app.win, MARGIN, MARGIN, LEFT_W, WIN_H - 3 * MARGIN - 2 * ROW_H - 4, 0);
        app.scan = ui_button_new(app.win, MARGIN, WIN_H - MARGIN - 2 * ROW_H - 4 + MARGIN - 4, LEFT_W, ROW_H, "Scan");
        int y = MARGIN;
        ui_label_new(app.win, RIGHT_X, y + 4, 56, 16, "Address");
        app.addr = ui_field_new(app.win, RIGHT_X + 60, y, 70, ROW_H);
        ui_label_new(app.win, RIGHT_X + 150, y + 4, 44, 16, "Speed");
        app.speed = ui_dropdown_new(app.win, RIGHT_X + 198, y, 100, ROW_H);
        y += ROW_H + 6;
        ui_label_new(app.win, RIGHT_X, y + 4, 56, 16, "Register");
        app.reg = ui_field_new(app.win, RIGHT_X + 60, y, 70, ROW_H);
        ui_label_new(app.win, RIGHT_X + 150, y + 4, 44, 16, "Count");
        app.count = ui_field_new(app.win, RIGHT_X + 198, y, 70, ROW_H);
        app.read = ui_button_new(app.win, RIGHT_X + rw - 80, y, 80, ROW_H, "Read");
        y += ROW_H + 6;
        app.view = ui_hex_new(app.win, RIGHT_X, y, 0, 8 * 16 + 8);
        y += 8 * 16 + 8 + 6;
        ui_label_new(app.win, RIGHT_X, y + 4, 56, 16, "Bytes");
        app.bytes = ui_field_new(app.win, RIGHT_X + 60, y, rw - 60 - 90 - 126, ROW_H);
        app.write = ui_button_new(app.win, RIGHT_X + rw - 80 - 126, y, 80, ROW_H, "Write");
        app.wchanges = ui_button_new(app.win, RIGHT_X + rw - 120, y, 120, ROW_H, "Write changes");
        app.status = ui_label_new(app.win, MARGIN, WIN_H - MARGIN - 16, WIN_W - 2 * MARGIN, 16, "");
    }
    if (app.win == NULL || app.status == NULL || app.write == NULL || app.view == NULL
        || app.wchanges == NULL || app.speed == NULL || app.count == NULL || app.addr == NULL) {
        fprintf(stderr, "i2cgui: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    for (int i = 0; i < N_SPEEDS; i++)
        ui_list_add(app.speed, speeds[i].name, speeds[i].hz);
    ui_list_select(app.speed, DEFAULT_SPEED, true);
    ui_widget_set_text(app.count, DEFAULT_COUNT);
    ui_on(app.scan, UI_CLICKED, on_scan, NULL);
    ui_on(app.read, UI_CLICKED, on_read, NULL);
    ui_on(app.write, UI_CLICKED, on_write, NULL);
    ui_on(app.wchanges, UI_CLICKED, on_write_changes, NULL);
    ui_on(app.view, UI_CHANGED, on_view_changed, NULL);
    ui_on(app.view, UI_HEX_CURSOR, on_view_cursor, NULL);
    ui_hex_set_readonly(app.view, true);
    ui_widget_enable(app.wchanges, false);
    ui_on(app.list, UI_CHANGED, on_pick, NULL);
    ui_on(app.reg, UI_ACTIVATE, on_read, NULL);
    ui_on(app.count, UI_ACTIVATE, on_read, NULL);
    ui_on(app.bytes, UI_ACTIVATE, on_write, NULL);
    do_scan();
    ui_widget_focus(app.list);
    int status = ui_run() < 0 ? 1 : 0;
    ui_exit();
    return status;
}
