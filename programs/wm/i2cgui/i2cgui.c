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

#define WIN_W 680
#define WIN_H 330
#define MARGIN 8
#define LEFT_W 150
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
    ui_widget *list, *scan, *addr, *speed, *reg, *count, *read, *view, *bytes, *write, *status;
    uint8_t found[ACE_I2C_ADDR_MAX + 1];
    int nfound;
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

// ---- Actions ----------------------------------------------------------------------

static void do_scan(void)
{
    char text[IG_TEXT_MAX];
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
    if (ace_i2c_transfer(addr, read_speed(), &r, has_reg ? 1 : 0, buf, count) < 0) {
        ig_error_text(addr, errno, text, sizeof text);
        say(text);
        return;
    }
    ui_hex_set_data(app.view, buf, count);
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
        app.bytes = ui_field_new(app.win, RIGHT_X + 60, y, rw - 60 - 90, ROW_H);
        app.write = ui_button_new(app.win, RIGHT_X + rw - 80, y, 80, ROW_H, "Write");
        app.status = ui_label_new(app.win, MARGIN, WIN_H - MARGIN - 16, WIN_W - 2 * MARGIN, 16, "");
    }
    if (app.win == NULL || app.status == NULL || app.write == NULL || app.view == NULL
        || app.speed == NULL || app.count == NULL || app.addr == NULL) {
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
