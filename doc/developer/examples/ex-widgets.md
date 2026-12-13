# Example: a window with widgets

A window made of widgets: a check box that switches a text field on and off, a
progress bar that a button advances, and a list. The library repaints and calls
the callbacks; the program never draws. See [ui.h](../gui/ui.md) and the
[widget reference](../gui/ui-widgets.md).

## Example

C:

```c
#include <stdio.h>
#include <ui.h>

static ui_widget *field, *bar;
static int value;

static void on_check(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_widget_enable(field, ui_check_get(w));
}

static void on_step(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    value = (value + 20) % 120;
    ui_progress_set(bar, value > 100 ? 100 : value);
}

static void on_pick(ui_widget *list, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    int row = ui_list_selected(list);
    if (row >= 0)
        ui_widget_set_text(field, ui_list_text(list, row));
}

int main(void)
{
    if (ui_init() < 0) {
        perror("ui_init");
        return 1;
    }
    ui_window *win = ui_window_new("Widgets", 280, 200, 0);

    ui_widget *check = ui_check_new(win, 10, 10, 0, 0, "Enable the field");
    ui_check_set(check, true);
    ui_on(check, UI_CHANGED, on_check, NULL);

    field = ui_field_new(win, 10, 36, 260, 0);
    ui_widget_set_text(field, "type here");

    ui_widget *list = ui_list_new(win, 10, 70, 120, 70, 0);
    ui_list_add(list, "red", 1);
    ui_list_add(list, "green", 2);
    ui_list_add(list, "blue", 3);
    ui_on(list, UI_CHANGED, on_pick, NULL);

    ui_widget *step = ui_button_new(win, 150, 70, 0, 0, "Step");
    ui_on(step, UI_CLICKED, on_step, NULL);
    bar = ui_progress_new(win, 10, 160, 260, 20);
    ui_progress_set_text(bar, true);

    ui_run();
    ui_exit();
    return 0;
}
```
