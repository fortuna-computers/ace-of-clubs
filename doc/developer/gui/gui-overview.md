# GUI development overview

Programs with windows do not open the graphics card. They are **clients of the
window manager** (`/sys/wm/wm`), which owns the card in GUI mode, draws the menu
bar and the windows' frames, and gives each program the events of its own
windows.

```
  program A          program B
  (wm_client / ui)   (wm_client / ui)
        \               /          queues /wm (requests and events)
         +------+------+
                |
        window manager (wm)  ---- SPI ---->  graphics card
```

There are two libraries, one on top of the other:

| Library | Header | Use it for |
|---|---|---|
| window manager client | [`<wm_client.h>`](wm-client.md) | windows, drawing with the card's commands, events, menus, the clipboard |
| widget library | [`<ui.h>`](ui.md) | windows made of widgets (buttons, fields, lists...), callbacks, dialogs |
| terminal widget | [`<ui_term.h>`](ui-term.md) | a terminal emulator in a widget |
| code editor | [`<ui_code.h>`](ui-code.md) | source code editing in a widget |

The widget library is the usual choice; use `wm_client.h` alone for programs
that draw everything themselves (a game, a drawing area), and `<ui.h>`'s custom
widgets for a mix.

## Drawing

The card draws with its own command bytes, built with the card's client library
(`<fortuna_client.h>`: `fc_clear`, `fc_line`, `fc_rect`, `fc_text`...). Each
builder writes into a buffer and returns the bytes it wrote, or -1 when the
buffer is full. `wm_draw` sends a buffer of commands for one window's **client
part**, in that part's coordinates. A batch reaches the card together, never
mixed with another program's, and is clipped to the client part and to what
other windows leave visible. Programs with widgets do not draw: the widgets do.

## What the window manager does for you

- **Frames.** It draws every normal window's frame: a title bar with the title
  and the minimize, maximize and close boxes. Dragging the title bar moves the
  window; the edges and corners resize it. A fixed window has no maximize box
  and cannot be resized.
- **Focus.** A new window gets the keyboard focus; a click focuses and raises a
  window. Keys go to the focused window's program.
- **Pointer grab.** From a press in a window until every button is up, all
  mouse events go to that window, even outside it, so drags work.
- **Popups** (menus, drop-downs, tooltips) have no frame and are above normal
  windows. They are never focused. A press outside them sends the program
  `WM_EV_POPUP_OUTSIDE`, and closing them is the program's job.
- **Mouse motion** is merged when a program falls behind, and clicks never
  overtake the move that led to them.
- **Hung programs.** The window manager never waits for a program. One that
  does not read its events for 2 seconds while its queue is full is
  disconnected (its next call fails with `ECONNRESET`).
- **kshell.** Entering [kshell](../../user/kshell.md) empties the card. When it
  leaves, the window manager recreates every window and sends each program
  `WM_EV_LOST` (the card's images and fonts are gone: upload them again); the
  card's Expose events make the program redraw.

## Building a GUI program

Use the widget library as a [shared library](../shared-libraries.md), `ui`
(`/sys/lib/libui.so.1`, which needs `wm`, the window manager's client). With
make:

```make
include path/to/sdk/ace.mk

build/app: ACE_USES = ui
build/app: app.c $(ACE_DEPS)
	$(ACE_LINK)
```

With CMake: `ace_program(app SOURCES app.c USES ui)`. A program that talks to
the window manager without widgets uses `wm` instead.

The widget add-ons are libraries of their own: `uiterm` (the terminal widget,
with libvterm), `uicode` (the code editor) and `uiview` (the document view);
each needs `ui`, so `ACE_USES = uiview` is enough. The bookmarks dialog stays
static: add `$(ACE_UI_BM_ONLY)`, its sources without the widget library
(CMake: `SOURCES app.c ${ACE_UI_BM_ONLY} USES ui`).

**Static instead:** `$(ACE_UI)` (or `${ACE_UI}`) compiles the widget library
into the program, with the window manager's and the card's clients;
`$(ACE_WM_CLIENT)` the window manager's alone, and the add-ons without `_ONLY`
bring the widget library too. A program that uses libvterm builds with `-w`
(make: `CFLAGS += -w`; CMake: `CFLAGS -w`) because upstream's code warns under
`-Wall -Wextra`.

The window manager must be running (`wm &`, or the default boot session): a
program that cannot find it gets `ENOENT` from `wm_connect()` or `ui_init()`.

## Example

A window that fills itself with a color and a text, and ends when closed:

```c
#include <fortuna_client.h>
#include <stdio.h>
#include <string.h>
#include <wm_client.h>

static void paint(int win)
{
    uint8_t buf[256];
    size_t n = 0;
    n += fc_clear(buf + n, sizeof buf - n, 15);
    const char *text = "Hello, window!";
    n += fc_text(buf + n, sizeof buf - n, 10, 10, 0, 0, FC_TRANSPARENT,
                 text, (uint16_t)strlen(text));
    wm_draw(win, buf, n);
}

int main(void)
{
    if (wm_connect() < 0) {
        perror("wm_connect");
        return 1;
    }
    wm_window_spec spec = {
        .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = 200, .h = 60,
        .background = 15, .title = "Hello",
    };
    int win = wm_window_create(&spec);
    if (win < 0) {
        perror("wm_window_create");
        return 1;
    }

    wm_event ev;
    while (wm_event_next(&ev, -1) == 1) {
        if (ev.type == WM_EV_CARD && ev.card.type == FC_EV_EXPOSE &&
            ev.card.expose.count == 0)
            paint(win);
        else if (ev.type == WM_EV_CLOSE_REQUESTED)
            break;
    }
    wm_disconnect();
    return 0;
}
```

The Expose event says part of the window needs drawing (`count` is the number
of Expose events still to come for this batch: redraw on 0). More examples are
in [Examples](../examples/README.md).
