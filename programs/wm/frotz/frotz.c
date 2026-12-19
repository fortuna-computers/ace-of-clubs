// frotz: the Z-machine player (task 14.28). For now (14.28c) only the screen widget's demo:
// the window fills both Z-machine windows with sample text, to check styles, colors,
// rewrapping, the scrollbar and the history cap by eye. 14.28d replaces this main.
//
//   frotz
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui.h"
#include "zscreen.h"

#define WIN_W 640
#define WIN_H 400

enum { M_EXIT = 1, M_FONT, M_MORE, M_CLEAR, M_UPPER0, M_UPPER1, M_UPPER3, M_INPUT, M_ABOUT };

static struct {
    ui_window *win;
    ui_widget *screen;
    int font;
    int lines;              // numbered lines printed so far
} app;

static const zs_pen PLAIN = { 0, ZS_DEFAULT, ZS_DEFAULT };

static void print(const char *s, zs_pen pen)
{
    zs_lower_print(app.screen, s, strlen(s), pen);
}

static void status_line(void)
{
    int rows, cols;
    zs_size(app.screen, &rows, &cols);
    char *bar = malloc((size_t)cols + 1);
    if (bar == NULL)
        return;
    const char *left = " West of House", *right = "Score: 0  Moves: 1 ";
    memset(bar, ' ', (size_t)cols);
    bar[cols] = '\0';
    memcpy(bar, left, strlen(left) < (size_t)cols ? strlen(left) : (size_t)cols);
    if (strlen(right) < (size_t)cols)
        memcpy(bar + cols - strlen(right), right, strlen(right));
    zs_upper_put(app.screen, 0, 0, bar, (zs_pen){ ZS_REVERSE, ZS_DEFAULT, ZS_DEFAULT });
    free(bar);
}

static void upper_rows(int n)
{
    zs_set_upper(app.screen, n);
    zs_upper_clear(app.screen, PLAIN);
    if (n > 0)
        status_line();
    if (n > 1)
        zs_upper_put(app.screen, 1, 2, "A second row, in color", (zs_pen){ 0, 4, 11 });
    if (n > 2)
        zs_upper_put(app.screen, 2, 2, "Bold, italic and both", (zs_pen){ ZS_BOLD | ZS_ITALIC, ZS_DEFAULT, ZS_DEFAULT });
}

static void sample(void)
{
    print("ZORK I: The Great Underground Empire (demo text)\n", (zs_pen){ ZS_BOLD, ZS_DEFAULT, ZS_DEFAULT });
    print("You are standing in an open field west of a white house, with a boarded front door. "
          "There is a small mailbox here. This long paragraph wraps at spaces and rewraps when "
          "the window is resized or the font changes; a word longer than the line, like "
          "Supercalifragilisticexpialidocious_Supercalifragilisticexpialidocious_Supercalifragilisticexpialidocious, "
          "breaks at the character.\n\n", PLAIN);
    print("Styles: ", PLAIN);
    print("bold ", (zs_pen){ ZS_BOLD, ZS_DEFAULT, ZS_DEFAULT });
    print("italic ", (zs_pen){ ZS_ITALIC, ZS_DEFAULT, ZS_DEFAULT });
    print("both ", (zs_pen){ ZS_BOLD | ZS_ITALIC, ZS_DEFAULT, ZS_DEFAULT });
    print("reverse ", (zs_pen){ ZS_REVERSE, ZS_DEFAULT, ZS_DEFAULT });
    print("fixed\n", (zs_pen){ ZS_FIXED, ZS_DEFAULT, ZS_DEFAULT });
    print("Colors: ", PLAIN);
    for (int c = 1; c < 16; c++) {
        char s[8];
        snprintf(s, sizeof s, "%d ", c);
        print(s, (zs_pen){ 0, (uint8_t)c, ZS_DEFAULT });
    }
    print("\nOn colors: ", PLAIN);
    for (int c = 0; c < 16; c++) {
        char s[8];
        snprintf(s, sizeof s, " %d ", c);
        print(s, (zs_pen){ 0, c == 0 ? 15 : 0, (uint8_t)c });
    }
    print("\nAccents: \xc3\xa1\xc3\xa9\xc3\xad\xc3\xb3\xc3\xba \xc3\xa7\xc3\xa3\xc3\xb5 \xc3\xb1\n\n>", PLAIN);
}

static void more_lines(int n)
{
    for (int i = 0; i < n; i++) {
        char s[64];
        snprintf(s, sizeof s, "Numbered line %d of the history test\n", ++app.lines);
        print(s, PLAIN);
    }
}

static void send_menu(void)
{
    static const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_EXIT, 0, 0, "Exit" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_FONT, 0, 0, "Font..." },
        { 1, 0, M_MORE, 0, 0, "Add 100 lines" },
        { 1, 0, M_CLEAR, 0, 0, "Clear the screen" },
        { 1, 0, M_INPUT, 0, 0, "Show an input line" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, M_UPPER0, 0, 0, "No upper window" },
        { 1, 0, M_UPPER1, 0, 0, "Upper window, 1 row" },
        { 1, 0, M_UPPER3, 0, 0, "Upper window, 3 rows" },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_ABOUT, 0, 0, "About" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_EXIT:
        ui_widget_destroy(app.win);
        break;
    case M_FONT: {
        int f = app.font;
        if (ui_font_dialog_run(app.win, NULL, &f) == UI_ID_OK && f != app.font) {
            app.font = f;
            zs_set_font(app.screen, f);
        }
        break;
    }
    case M_MORE:
        more_lines(100);
        break;
    case M_CLEAR:
        zs_lower_clear(app.screen, PLAIN);
        print("The screen was cleared; the old text is above.\n>", PLAIN);
        break;
    case M_INPUT:
        zs_set_input(app.screen, "open mailbox and take the leaflet", 12);
        break;
    case M_UPPER0: upper_rows(0); break;
    case M_UPPER1: upper_rows(1); break;
    case M_UPPER3: upper_rows(3); break;
    case M_ABOUT:
        ui_message_box_run(app.win, "Frotz", "Demo of the Z-machine screen widget (14.28c).",
                           UI_MB_OK | UI_MB_INFO);
        break;
    }
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_size *s = arg;
    ui_widget_move(app.screen, 0, 0, s->w, s->h);
}

static void on_screen_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    status_line();      // the bar's width is the screen's
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        fprintf(stderr, "usage: frotz\n");
        return 2;
    }
    if (ui_init() < 0) {
        fprintf(stderr, "frotz: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    int status = 1;
    app.win = ui_window_new("Frotz", WIN_W, WIN_H, UI_RESIZABLE);
    app.screen = app.win ? zs_new(app.win, 0, 0, WIN_W, WIN_H, 0) : NULL;
    if (app.screen == NULL) {
        fprintf(stderr, "frotz: can't build the window: %s\n", strerror(errno));
    } else {
        ui_on(app.win, UI_RESIZED, on_resized, NULL);
        ui_on(app.win, UI_MENU, on_menu, NULL);
        ui_on(app.screen, UI_CHANGED, on_screen_changed, NULL);
        send_menu();
        upper_rows(1);
        sample();
        ui_widget_focus(app.screen);
        status = ui_run() < 0 ? 1 : 0;
    }
    ui_exit();
    return status;
}
