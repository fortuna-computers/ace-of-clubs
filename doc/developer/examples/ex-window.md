# Example: a simple window

A window drawn with the window manager's client library: it shows the last key
typed and where the mouse was clicked, and ends when its close box is clicked.
See [GUI development](../gui/README.md) and [wm_client.h](../gui/wm-client.md).

## Example

C:

```c
#include <fortuna_client.h>
#include <stdio.h>
#include <string.h>
#include <wm_client.h>

static char message[64] = "press a key or click";

static void paint(int win)
{
    uint8_t buf[512];
    size_t n = 0;
    n += fc_clear(buf + n, sizeof buf - n, 15);
    n += fc_text(buf + n, sizeof buf - n, 8, 8, 0, 0, FC_TRANSPARENT, message,
                 (uint16_t)strlen(message));
    wm_draw(win, buf, n);
}

int main(void)
{
    if (wm_connect() < 0) {
        perror("wm_connect");
        return 1;
    }
    wm_window_spec spec = {
        .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = 260, .h = 60,
        .background = 15, .title = "Events",
    };
    int win = wm_window_create(&spec);
    if (win < 0) {
        perror("wm_window_create");
        return 1;
    }

    wm_event ev;
    while (wm_event_next(&ev, -1) == 1) {
        if (ev.type == WM_EV_CLOSE_REQUESTED)
            break;
        if (ev.type != WM_EV_CARD)
            continue;
        const FcEvent *c = &ev.card;
        if (c->type == FC_EV_EXPOSE && c->expose.count == 0) {
            paint(win);
        } else if (c->type == FC_EV_KEYBOARD && c->pressed && c->key.ch >= 0x20 &&
                   c->key.ch < 0x7f) {
            snprintf(message, sizeof message, "key '%c'", (char)c->key.ch);
            paint(win);
        } else if (c->type == FC_EV_MOUSE_BUTTON && c->pressed) {
            snprintf(message, sizeof message, "click at %d,%d", c->mouse_button.x,
                     c->mouse_button.y);
            paint(win);
        }
    }
    wm_disconnect();
    return 0;
}
```
