// wm: the window manager (tasks 9.0.3, 9.1.1, 9.1.2, 9.1.3, 9.2.13; wm.h, doc/wm.md).
//
//   wm [-v] [-s]  run: take the graphics card in GUI mode and serve clients
//               on /wm until killed, Ctrl+Alt+Backspace or the Start menu's
//               Quit GUI (start it with `wm &`); -v logs every message;
//               -s: a session started by init (task 9.6): no Quit GUI
//   wm list     print the running WM's clients and windows
//   wm reload   make the running WM reread its theme ([wm] settings)
//   wm clip     print the clipboard (no newline added)
//   wm clip set [WORDS...]  set it to the words joined by spaces, or stdin
//   wm clip clear           empty it
//
// This file: the card (open, GUI mode, writes, events), the main loop, and
// what each card event means for the clients.
#include "wm.h"
#include "wm_aspect.h"
#include "wm_desks.h"
#include "wm_lend.h"
#include "wm_saver.h"

#include <ace/config.h>
#include <ace/gpu.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "wm_client.h"

#define INFO_WAIT_MS 200          // an upload's info query
#define START_WAIT_MS 1000        // the first one, after the switch to GUI mode
#define SYNCS_MAX 256

bool wm_verbose;
bool wm_session;
wm_screen_info wm_screen_now;
uint8_t wm_res_asked = FC_RESOLUTION_640X480;
static bool refused_848;       // the card answered a 848x480 request with another resolution
static bool switch_recheck;    // the first answer after it did not show it: asked once more
static bool switch_pending;    // 848x480 was just asked for: the next info answer says if the card agreed
wm_theme wm_theme_now;

static int gpu = -1;              // the events fd; -1 while the card is lent
static int gpu_plain = -1;        // while lent: a plain fd, so the card stays out of terminal mode
static wm_lend_state lend;        // full screen (task 9.17d)
static wm_saver_state saver = { .pid = -1 };   // the screen saver (task 9.29b)
static mqd_t hello_q = -1;
static FcParser parser;
static bool quit;
static unsigned card_errors;

// The last info event, and how many have come.
static FcInfo card_info;
static unsigned infos;

static wm_grab grab;
static bool grab_motion;          // every window's motion on, for the grab
static uint8_t swallowed;         // buttons whose release is kept (a press that closed popups)
static wm_keys keys;
static wm_repeat repeat;

// SYNCs waiting for their echo, oldest first: echoes come back in order.
static struct {
    uint32_t serial;
    uint16_t req;
    uint8_t tag;
} syncs[SYNCS_MAX];
static int sync_head, sync_count;
static uint8_t sync_tag;

static void handle_event(const FcEvent *ev);

// ---- Logs and time ------------------------------------------------------

static void vlog(const char *fmt, va_list ap)
{
    fputs("wm: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
}

void wm_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vlog(fmt, ap);
    va_end(ap);
}

void wm_debug(const char *fmt, ...)
{
    if (!wm_verbose)
        return;
    va_list ap;
    va_start(ap, fmt);
    vlog(fmt, ap);
    va_end(ap);
}

long wm_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

// ---- The card -----------------------------------------------------------

void wm_cmd_add(wm_cmd *c, int k)
{
    if (k < 0) {   // a programming error: the buffers are sized for their commands
        wm_log("command buffer full");
        exit(3);
    }
    c->n += (size_t)k;
}

bool wm_card_lent(void)
{
    return lend.kind != WM_LEND_NONE;
}

// The one gate while the card is lent: everything written is dropped (the
// clock, the bar, clients' drawing and uploads); recover() redraws it all.
int wm_card_write(const void *buf, size_t n)
{
    if (n == 0 || wm_card_lent())
        return 0;
    if (write(gpu, buf, n) != (ssize_t)n) {
        wm_log("card write of %zu bytes failed: %s", n, strerror(errno));
        return -1;
    }
    return 0;
}

void wm_cmd_flush(wm_cmd *c)
{
    wm_card_write(c->b, c->n);
    c->n = 0;
}

// Handle the card's events waiting now.
static void read_events(void)
{
    uint8_t buf[512];
    ssize_t n = read(gpu, buf, sizeof buf);
    for (ssize_t i = 0; i < n; i++) {
        FcEvent ev;
        if (fc_parser_feed(&parser, buf[i], &ev))
            handle_event(&ev);
    }
}

// An info query, waiting up to ms for the answer and handling the events
// that come meanwhile. false: no answer.
static bool query_info(int ms)
{
    if (wm_card_lent())
        return false;   // no events to answer it
    unsigned before = infos;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_info);
    wm_cmd_flush(&c);
    long end = wm_now_ms() + ms;
    while (infos == before) {
        long left = end - wm_now_ms();
        if (left <= 0)
            return false;
        struct pollfd p = { .fd = gpu, .events = POLLIN };
        if (poll(&p, 1, (int)left) == 1)
            read_events();
    }
    return true;
}

long wm_card_largest_free(void)
{
    return query_info(INFO_WAIT_MS) ? (long)card_info.largest_free_block : -1;
}

uint8_t wm_card_protocol(void)
{
    return card_info.protocol_version;
}

void wm_sync_request(client_t *c, uint16_t req)
{
    if (wm_card_lent()) {   // its drawing is dropped: nothing to wait for
        wm_msg m = { .type = WM_REPLY, .req = req };
        cli_send(c, &m);
        return;
    }
    if (sync_count == SYNCS_MAX) {
        wm_msg m = { .type = WM_REPLY, .req = req, .reply = { .status = EBUSY } };
        cli_send(c, &m);
        return;
    }
    uint8_t tag = sync_tag++;
    syncs[(sync_head + sync_count++) % SYNCS_MAX] = (typeof(syncs[0])){ c->serial, req, tag };
    wm_cmd cmd = { 0 };
    WM_CMD(cmd, fc_echo, tag);
    wm_cmd_flush(&cmd);
}

// The oldest SYNC answered and dropped from the queue.
static void sync_answer_head(void)
{
    client_t *c = cli_by_serial(syncs[sync_head].serial);
    wm_msg m = { .type = WM_REPLY, .req = syncs[sync_head].req };
    sync_head = (sync_head + 1) % SYNCS_MAX;
    sync_count--;
    cli_send(c, &m);
}

// An echo came back: its SYNC is answered, and so is every older one whose
// echo got lost (the card has handled what came before this echo too).
static void echoed(uint8_t tag)
{
    int at = 0;
    while (at < sync_count && syncs[(sync_head + at) % SYNCS_MAX].tag != tag)
        at++;
    if (at == sync_count) {   // not ours (the kernel's own echo when the card was opened)
        if (sync_count > 0)
            wm_log("echo %u, but SYNC %u waits", tag, syncs[sync_head].tag);
        return;
    }
    if (at > 0)
        wm_log("echo %u: %d older SYNCs lost their echo, answered", tag, at);
    for (int i = 0; i <= at; i++)
        sync_answer_head();
}

// The card is lent or left GUI mode: the echoes the SYNCs wait for won't
// come; answer them.
static void syncs_answer_all(void)
{
    while (sync_count > 0)
        sync_answer_head();
}

// wm_screen_now from the resolution the card shows (or, with the switch not
// answered yet, the one asked for), and its window count.
static void screen_from_resolution(unsigned r)
{
    static const uint16_t sizes[][2] = {
        { 640, 480 }, { 640, 240 }, { 320, 240 }, { 848, 480 }, { 848, 240 }, { 424, 240 },
    };
    if (r >= 6)
        r = 0;
    wm_screen_now = (wm_screen_info){ sizes[r][0], sizes[r][1], card_info.max_windows };
}

static void screen_from_info(void)
{
    screen_from_resolution(card_info.resolution);
}

// ---- The theme -----------------------------------------------------------------

static bool config_get(void *ctx, const char *section, const char *key, char *buf, size_t size)
{
    (void)ctx;
    return ace_config_get(section, key, "", buf, size) == 0 && buf[0] != '\0';
}

// Read the [wm] and [ui] keys into wm_theme_now; bad values are logged.
static void theme_load(void)
{
    static char errors[1024];
    wm_theme_load(config_get, NULL, &wm_theme_now, errors, sizeof errors);
    for (char *line = errors, *end; *line != '\0'; line = end + 1) {
        end = strchr(line, '\n');
        if (end == NULL)
            break;
        *end = '\0';
        wm_log("theme: %s", line);
    }
}

// The screen saver's keys (read with the theme).
static void saver_load(void)
{
    char name[WM_SAVER_NAME_MAX + 8] = "", minutes[16] = "";
    if (!config_get(NULL, "wm", "screensaver", name, sizeof name))
        snprintf(name, sizeof name, "starfield");   // the default (gui.md, 9.29)
    config_get(NULL, "wm", "screensaver_minutes", minutes, sizeof minutes);
    bool bad;
    wm_saver_configure(&saver, name, minutes, wm_now_ms(), &bad);
    if (bad)
        wm_log("screensaver: wm.screensaver_minutes \"%s\" isn't a number of minutes; using %d",
               minutes, WM_SAVER_MINUTES_DEFAULT);
}

void wm_saver_gone(int pid)
{
    if (wm_saver_ended(&saver, pid, wm_now_ms()))
        wm_log("screensaver: pid %d ended", pid);
}

// The idle time is up: start the saver (once per idle stretch).
static void saver_tick(void)
{
    long now = wm_now_ms();
    if (!wm_saver_due(&saver, now, lend.kind != WM_LEND_NONE))
        return;
    wm_saver_started(&saver, start_screensaver(saver.name));
}

void wm_theme_reload_now(void)
{
    wm_log("theme reloaded");
    saver_load();
    dialog_close();
    switcher_close();
    bar_close();
    pmenu_close();
    theme_load();
    wins_theme_changed();
    bar_theme_changed();
    clis_theme_changed();
}

void wm_quit(void)
{
    quit = true;
}

// ---- Events from the card ---------------------------------------------------

void wm_window_gone(uint16_t id)
{
    if (wm_grab_window_gone(&grab, id) && grab_motion) {
        grab_motion = false;
        wins_motion_all(false);
    }
}

// kshell put the card in terminal mode, or a client had it full screen:
// its windows and slots may be gone. why: for the log.
static void recover(const char *why)
{
    wm_log("%s: recreating %d windows", why, win_count(NULL));
    // The resolution follows the monitor's aspect (16.46): ask for the one
    // the info answer allows, and fit the windows when the size changes.
    uint16_t old_w = wm_screen_now.width, old_h = wm_screen_now.height;
    wm_res_asked = wm_want_resolution(&card_info, refused_848);
    switch_pending = wm_res_asked == FC_RESOLUTION_848X480 && card_info.resolution != wm_res_asked;
    switch_recheck = false;
    screen_from_resolution(wm_res_asked);
    bool resized = old_w != wm_screen_now.width || old_h != wm_screen_now.height;
    if (resized) {
        wm_log("screen %ux%u -> %ux%u", old_w, old_h, wm_screen_now.width, wm_screen_now.height);
        wins_screen_changed();
    }
    syncs_answer_all();   // their echoes went with the card's state
    grab = (wm_grab){ 0 };
    grab_motion = false;
    swallowed = 0;
    dialog_lost();
    switcher_lost();
    pmenu_lost();
    wins_recreate();
    desktop_setup();
    bar_setup();
    clis_lost();
    if (resized)
        clis_screen_changed();
    // What the card shows now: the info case checks that it took the resolution.
    // The pointer is shown: a full-screen program may have hidden it and
    // ended without showing it again (killed).
    wm_cmd c = { 0 };
    WM_CMD(c, fc_pointer, true);
    WM_CMD(c, fc_info);
    wm_cmd_flush(&c);
}

// An info answer in GUI mode: does the card show the resolution the WM asked
// for, and is it the one the monitor's aspect calls for? False: recover()
// asks again. A 848x480 request the card did not take is remembered
// (refused_848), so the next recover() asks for 640x480: one switch per
// answer, no loop.
static bool resolution_settled(const FcInfo *info)
{
    if (switch_pending && info->resolution == wm_res_asked)
        switch_pending = false;   // the card took it
    if (switch_pending && wm_res_asked == FC_RESOLUTION_848X480) {
        // An answer to a query sent before our switch looks the same as a
        // refusal: ask once more; the second answer is surely after it.
        if (!switch_recheck) {
            switch_recheck = true;
            wm_cmd c = { 0 };
            WM_CMD(c, fc_info);
            wm_cmd_flush(&c);
            return true;
        }
        switch_pending = switch_recheck = false;
        refused_848 = true;
        wm_log("the card refused 848x480 GUI: staying at 640x480");
        return false;
    }
    return info->resolution == wm_res_asked &&
           wm_want_resolution(info, refused_848) == wm_res_asked;
}

// ---- Full screen (task 9.17d) --------------------------------------------

int wm_fullscreen_request(client_t *c, uint16_t window, bool on)
{
    if (!on) {
        int err = wm_lend_give_back(&lend, c->serial, wm_now_ms());
        if (err == 0)
            wm_log("card back from client %d", c->pid);
        return err;   // the retake follows in the loop
    }
    win_t *w = window != 0 ? win_find(window) : NULL;
    wm_lend_state next = lend;
    int err = wm_lend_ask(&next, c->serial, w != NULL && w->owner == c,
                          w != NULL && w == win_focused(), cli_shot_running());
    if (err != 0)
        return err;
    // The plain fd first: with no gpu fd open the card would drop to
    // terminal mode (kernel/gfx/gfx.c).
    int plain = ace_gpu_open(0);
    if (plain < 0) {
        wm_log("can't lend the card to client %d: no plain gpu fd: %s", c->pid, strerror(errno));
        return EIO;
    }
    // Close what the WM shows over the windows and forget the input state,
    // while the card still takes writes.
    dialog_close();
    switcher_close();
    bar_close();
    pmenu_close();
    if (grab_motion)
        wins_motion_all(false);
    grab = (wm_grab){ 0 };
    grab_motion = false;
    swallowed = 0;
    keys = (wm_keys){ 0 };
    wm_repeat_stop(&repeat);
    syncs_answer_all();
    lend = next;
    close(gpu);
    gpu = -1;
    gpu_plain = plain;
    wm_log("card lent to client %d (window %u)", c->pid, window);
    return 0;
}

void wm_lend_client_gone(client_t *c)
{
    if (wm_lend_give_back(&lend, c->serial, wm_now_ms()) == 0)
        wm_log("card back from client %d (it is gone)", c->pid);
}

// A retake try when one is due: the events fd again, then GUI mode and
// every window back (recover). EBUSY: the holder (or another program)
// still has the card's events; tried again as wm_lend.c says.
static void retake(void)
{
    long now = wm_now_ms();
    if (!wm_lend_retake_due(&lend, now))
        return;
    bool first = lend.next == lend.since;
    int fd = ace_gpu_open(ACE_GPU_EVENTS);
    int err = errno;
    if (wm_lend_retake_result(&lend, fd >= 0, now))
        wm_log("can't take the card back for 1 s (%s): trying every second", strerror(err));
    else if (fd < 0 && first)
        wm_log("can't take the card back yet (%s): trying again", strerror(err));
    if (fd < 0)
        return;
    gpu = fd;
    fcntl(gpu, F_SETFL, O_NONBLOCK);
    fc_parser_init(&parser);
    close(gpu_plain);
    gpu_plain = -1;
    wm_saver_input(&saver, wm_now_ms());   // the key that ended a saver isn't idle time
    recover("the card is back from full screen");
}

static client_t *owner_of(uint16_t window)
{
    win_t *w = window != 0 ? win_find(window) : NULL;
    return w != NULL ? w->owner : NULL;
}

// A window that owns a modal dialog: no keys or mouse for its client part.
static bool blocked(uint16_t window)
{
    win_t *w = window != 0 ? win_find(window) : NULL;
    return w != NULL && win_blocked(w);
}

static void keyboard(const FcEvent *ev)
{
    wm_repeat_event(&repeat, ev, wm_now_ms());
    if (repeat.active)
        repeat.ev.window = wm_focus;   // where the repeat belongs
    switch (wm_keys_filter(&keys, ev)) {
    case WM_KEY_QUIT:
        wm_repeat_stop(&repeat);
        wm_log("Ctrl+Alt+Backspace: quitting");
        wm_quit();
        break;
    case WM_KEY_DISCONNECT: {
        wm_repeat_stop(&repeat);   // one disconnect per press
        client_t *c = owner_of(wm_focus);
        if (c != NULL) {
            wm_log("client %d closed by Ctrl+Alt+W", c->pid);
            cli_disconnect(c, "Ctrl+Alt+W");
        }
        break;
    }
    case WM_KEY_SWALLOW:
        break;
    case WM_KEY_FORWARD:
        if (switcher_key(ev)) {   // Alt+Tab, and every key while its box is open
            if (ev->pressed)
                wm_keys_keep(&keys, ev->key.hid);
            break;
        }
        bool move;
        int desk = wm_desk_key(ev, &move);
        if (desk >= 0) {   // Alt+1..4, Alt+Shift+1..4; not during a pointer grab
            if (!grab.active) {
                if (!move)
                    desk_switch(desk);
                else if (win_focused() != NULL)
                    desk_move(win_focused(), desk);
            }
            wm_keys_keep(&keys, ev->key.hid);
            break;
        }
        if (ev->pressed && pmenu_key(ev)) {   // every key while a popup menu is open
            wm_keys_keep(&keys, ev->key.hid);
            break;
        }
        if (ev->pressed && bar_key(ev)) {
            wm_keys_keep(&keys, ev->key.hid);   // the release is the menus' too
            break;
        }
        if (dialog_owns(ev->window)) {
            dialog_key(ev);
            break;
        }
        if (blocked(ev->window))
            break;   // before the focus moved on to its dialog
        cli_card_event(owner_of(ev->window), ev);
        break;
    }
}

// A press outside a client's open popups: POPUP_OUTSIDE for each of them.
// Returns whether any client got one (the press then goes nowhere).
static bool popups_outside(const FcEvent *ev)
{
    win_t *pressed = win_find(ev->window);
    bool any = false;
    for (int i = 0; i < WM_CLIENTS_MAX; i++) {
        client_t *c = &wm_clients[i];
        if (!c->used || (pressed != NULL && pressed->popup && pressed->owner == c))
            continue;
        for (int j = 0; j < WM_WINDOWS_MAX; j++) {
            win_t *w = &wm_windows[j];
            if (w->used && w->popup && w->owner == c) {
                wm_msg m = { .type = WM_POPUP_OUTSIDE, .id = w->id };
                cli_send(c, &m);
                any = true;
            }
        }
    }
    return any;
}

// A mouse event for the clients' windows, through the pointer grab.
static void route(const FcEvent *ev)
{
    FcEvent out;
    int r = wm_grab_route(&grab, ev, win_origin, NULL, &out);
    if (r & WM_ROUTE_STARTED) {
        win_t *w = win_find(out.window);
        if (w != NULL && w->motion) {
            grab_motion = true;
            wins_motion_all(true);
        }
    }
    if ((r & WM_ROUTE_DELIVER) && !blocked(out.window)) {
        client_t *c = owner_of(out.window);
        if (out.type == FC_EV_MOUSE_MOTION)
            cli_motion(c, &out);
        else
            cli_card_event(c, &out);
    }
    if ((r & WM_ROUTE_ENDED) && grab_motion) {
        grab_motion = false;
        wins_motion_all(false);
    }
}

static void mouse(const FcEvent *ev)
{
    bool button = ev->type == FC_EV_MOUSE_BUTTON && ev->mouse_button.button <= FC_BUTTON_MIDDLE;
    uint8_t bit = button ? (uint8_t)(1 << ev->mouse_button.button) : 0;
    if (button && !ev->pressed && (swallowed & bit)) {
        swallowed &= (uint8_t)~bit;
        return;
    }
    if (switcher_owns(ev->window))
        return;   // the Alt+Tab box: keys only
    if (bar_owns(ev->window)) {   // the bar and its menus are the WM's
        if (button && ev->pressed && !grab.active)
            popups_outside(ev);   // the clients' popups close; the press is the bar's
        bar_mouse(ev);
        return;
    }
    if (pmenu_owns(ev->window)) {   // a program's popup menu, the WM's to run
        if (button && ev->pressed && !grab.active)
            popups_outside(ev);
        // The press that opened it may still be held: its release ends the
        // grab (the program gets it, as any release of its press). Moved
        // to the screen before a pick closes the menu's windows.
        FcEvent release = *ev;
        pmenu_to_screen(&release);
        pmenu_mouse(ev);
        if (grab.active && button && !ev->pressed)
            route(&release);
        return;
    }
    if (!grab.active && pmenu_press_outside(ev)) {
        swallowed |= bit;   // it closed the popup menu, and goes nowhere
        return;
    }
    if (!grab.active && bar_press_outside(ev)) {
        swallowed |= bit;   // it closed the menus, and goes nowhere
        return;
    }
    if (!grab.active && dialog_owns(ev->window)) {   // the WM's dialog
        if (button && ev->pressed)
            popups_outside(ev);
        dialog_mouse(ev);
        return;
    }
    if (button) {
        if (ev->pressed) {
            win_t *w = win_find(ev->window);
            if (w != NULL && w->popup)
                win_raised(w->id);   // the card raises a pressed popup, without focus
            if (!grab.active && popups_outside(ev)) {
                swallowed |= bit;
                return;
            }
            // The card sends a move zone's double click as a frame-part
            // press (protocol 6); a maximized frame's presses come anyway.
            if (!grab.active && ev->part == FC_PART_FRAME && ev->mouse_button.double_click
                && ev->mouse_button.button == FC_BUTTON_LEFT
                && win_title_double_click(ev->window, ev->mouse_button.x, ev->mouse_button.y)) {
                swallowed |= bit;   // its release isn't the program's
                return;
            }
        }
    }
    route(ev);
}

static wm_rect rect_of(int16_t x, int16_t y, uint16_t w, uint16_t h)
{
    return (wm_rect){ x, y, w, h };
}

static void handle_event(const FcEvent *ev)
{
    if (ev->type == FC_EV_KEYBOARD || ev->type == FC_EV_MOUSE_BUTTON
        || ev->type == FC_EV_MOUSE_MOTION)
        wm_saver_input(&saver, wm_now_ms());
    switch (ev->type) {
    case FC_EV_KEYBOARD:
        keyboard(ev);
        break;
    case FC_EV_MOUSE_BUTTON:
    case FC_EV_MOUSE_MOTION:
        mouse(ev);
        break;
    case FC_EV_EXPOSE:
        if (bar_owns(ev->window)) {
            if (ev->expose.count == 0)
                bar_exposed(ev->window);
        } else if (pmenu_owns(ev->window)) {
            if (ev->expose.count == 0)
                pmenu_exposed(ev->window);
        } else if (dialog_owns(ev->window)) {
            dialog_exposed(ev);
        } else if (switcher_owns(ev->window)) {
            if (ev->expose.count == 0)
                switcher_exposed(ev->window);
        } else if (ev->window == 0) {
            desktop_exposed(ev);
        } else if (ev->part == FC_PART_CLIENT)
            cli_card_event(owner_of(ev->window), ev);
        else if (ev->expose.count == 0)
            win_frame_exposed(ev->window);
        break;
    case FC_EV_CONFIGURED:
        dialog_configured(ev->window, rect_of(ev->configured.x, ev->configured.y,
                                              ev->configured.w, ev->configured.h));
        win_configured(ev->window, rect_of(ev->configured.x, ev->configured.y,
                                           ev->configured.w, ev->configured.h));
        break;
    case FC_EV_RESIZE_REQUESTED:
        win_resize_requested(ev->window, rect_of(ev->resize_requested.x, ev->resize_requested.y,
                                                 ev->resize_requested.w, ev->resize_requested.h));
        break;
    case FC_EV_FRAME_BUTTON:
        if (dialog_owns(ev->window))
            dialog_frame_button(ev);
        else
            win_frame_button(ev);
        break;
    case FC_EV_FOCUS_CHANGED:
        win_focus_changed(ev->window, ev->focus_changed.previous);
        if (dialog_owns(ev->window) || dialog_owns(ev->focus_changed.previous))
            dialog_focus_changed();
        break;
    case FC_EV_ECHO:
        echoed(ev->echo);
        break;
    case FC_EV_SCREENSHOT:
        cli_shot_chunk(&ev->screenshot);
        break;
    case FC_EV_FRAME_SHOWN:
        win_frame_shown(ev);
        break;
    case FC_EV_ASPECT_CHANGED: {
        // Ctrl+F12 setup menu (protocol 7). The card has already adapted; ask
        // what it shows now (the INFO case below recovers if it cleared us).
        wm_log("the monitor is now %s: asking the card",
               ev->aspect == FC_ASPECT_16_9 ? "16:9" : "4:3");
        wm_cmd c = { 0 };
        WM_CMD(c, fc_info);
        wm_cmd_flush(&c);
        break;
    }
    case FC_EV_INFO:
        card_info = ev->info;
        infos++;
        if (ev->info.mode != FC_MODE_GUI && gpu >= 0 && wm_screen_now.max_windows != 0)
            recover("the card left GUI mode (kshell?)");
        else if (ev->info.mode == FC_MODE_GUI && wm_screen_now.max_windows != 0 &&
                 !resolution_settled(&ev->info))
            recover("the card changed resolution");
        else {
            if (ev->info.mode == FC_MODE_GUI && wm_screen_now.max_windows != 0)
                screen_from_resolution(wm_res_asked);   // the window count may differ here
            bar_card_info(wins_card_info(&ev->info), ev->info.largest_free_block);
        }
        break;
    case FC_EV_ERROR:
        card_errors++;
        wm_log("card event stream out of sync (byte 0x%02X; %u so far)", ev->error_byte,
               card_errors);
        break;
    }
}

// ---- Start, loop, end ----------------------------------------------------

static int start(void)
{
    struct mq_attr a = { .mq_maxmsg = WM_HELLO_MAXMSG, .mq_msgsize = WM_HELLO_MSGSIZE };
    hello_q = mq_open(WM_QUEUE, O_CREAT | O_EXCL | O_RDONLY | O_NONBLOCK, 0600, &a);
    if (hello_q < 0) {
        if (errno == EEXIST)
            wm_log("another window manager is running (" WM_QUEUE " exists)");
        else
            wm_log(WM_QUEUE ": %s", strerror(errno));
        return -1;
    }
    gpu = ace_gpu_open(ACE_GPU_EVENTS);
    if (gpu < 0) {
        if (errno == EBUSY)
            wm_log("the graphics card is busy: another program reads its events");
        else
            wm_log("no graphics card: %s", strerror(errno));
        return -1;
    }
    fcntl(gpu, F_SETFL, O_NONBLOCK);
    fc_parser_init(&parser);
    theme_load();
    saver_load();
    wm_cmd c = { 0 };
    wins_setup(&c);
    wm_cmd_flush(&c);
    // Asked again when unanswered or implausible: a stream out of step (seen
    // once, early after boot) loses the answer or garbles it (16.4), and the
    // next event start puts the stream back.
    bool answered = false, gui = false;
    for (int i = 0; i < 3 && !gui; i++) {
        answered = query_info(START_WAIT_MS) || answered;
        gui = answered && card_info.max_windows != 0 && card_info.mode == FC_MODE_GUI;
    }
    if (!answered) {
        wm_log("the graphics card doesn't answer its info query");
        return -1;
    }
    if (!gui) {
        wm_log("the graphics card has no GUI mode");
        return -1;
    }
    screen_from_info();
    // The monitor may be 16:9: the info answer says (16.46). Switch before the
    // desktop and the bar are drawn; a refusal leaves 640x480.
    uint8_t want = wm_want_resolution(&card_info, refused_848);
    if (card_info.resolution != want) {
        wm_res_asked = want;
        wm_cmd s = { 0 };
        wins_setup(&s);
        wm_cmd_flush(&s);
        if (!query_info(START_WAIT_MS) || card_info.resolution != want) {
            wm_log("the card refused 848x480 GUI: staying at 640x480");
            refused_848 = true;
            wm_res_asked = FC_RESOLUTION_640X480;
            wins_setup(&s);
            wm_cmd_flush(&s);
            query_info(START_WAIT_MS);
        }
        screen_from_info();
    }
    desktop_setup();
    bar_setup();
    wm_log("running: %ux%u, up to %u windows", wm_screen_now.width, wm_screen_now.height,
           wm_screen_now.max_windows);
    return 0;
}

static void take_hellos(void)
{
    uint8_t buf[WM_HELLO_MSGSIZE];
    ssize_t n;
    while ((n = mq_receive(hello_q, (char *)buf, sizeof buf, NULL)) >= 0) {
        wm_msg m;
        if (wm_unpack(buf, (size_t)n, &m) != 0 || m.type != WM_HELLO)
            wm_log("a bad message on " WM_QUEUE " dropped");
        else
            cli_hello(&m);
    }
}

static void loop(void)
{
    while (!quit) {
        struct pollfd fds[2 + 2 * WM_CLIENTS_MAX];
        client_t *who[2 + 2 * WM_CLIENTS_MAX];
        uint32_t serial[2 + 2 * WM_CLIENTS_MAX];
        nfds_t n = 0;
        fds[n++] = (struct pollfd){ .fd = gpu, .events = POLLIN };
        fds[n++] = (struct pollfd){ .fd = hello_q, .events = POLLIN };
        for (int i = 0; i < WM_CLIENTS_MAX; i++) {
            client_t *c = &wm_clients[i];
            if (!c->used)
                continue;
            who[n] = c;
            serial[n] = c->serial;
            fds[n++] = (struct pollfd){ .fd = c->out, .events = POLLIN };
            who[n] = c;
            serial[n] = c->serial;
            fds[n++] = (struct pollfd){ .fd = c->in, .events = c->bl_count > 0 ? POLLOUT : 0 };
        }
        int timeout = clis_timeout(), bar = bar_timeout();
        if (timeout < 0 || (bar >= 0 && bar < timeout))
            timeout = bar;
        int mon = monitor_timeout();
        if (timeout < 0 || (mon >= 0 && mon < timeout))
            timeout = mon;
        int rep = wm_repeat_timeout(&repeat, wm_now_ms());
        if (timeout < 0 || (rep >= 0 && rep < timeout))
            timeout = rep;
        int back = wm_lend_timeout(&lend, wm_now_ms());
        if (timeout < 0 || (back >= 0 && back < timeout))
            timeout = back;
        int idle = lend.kind == WM_LEND_NONE ? wm_saver_timeout(&saver, wm_now_ms()) : -1;
        if (timeout < 0 || (idle >= 0 && idle < timeout))
            timeout = idle;
        if (poll(fds, n, timeout) < 0 && errno != EINTR) {
            wm_log("poll: %s", strerror(errno));
            return;
        }
        if (gpu >= 0 && (fds[0].revents & POLLIN))   // -1 while lent: poll skips it
            read_events();
        if (fds[1].revents & POLLIN)
            take_hellos();
        for (nfds_t i = 2; i < n && !quit; i++) {
            client_t *c = who[i];
            if (!c->used || c->serial != serial[i])
                continue;   // gone during this round
            short got = fds[i].revents;
            bool is_out = (i % 2) == 0;
            if (is_out && (got & POLLIN))
                cli_receive(c);   // one message per client per round: fairness
            else if (got & POLLHUP)
                cli_disconnect(c, "it closed its queues");
        }
        FcEvent again;
        if (wm_repeat_due(&repeat, wm_now_ms(), &again)) {
            // A key held while the focus moves (a dialog ends on Enter) must not
            // go on to the next window: Enter repeated into Files' list opened
            // a hex editor per repeat (16.37).
            if (again.window == wm_focus)
                keyboard(&again);
            else
                wm_repeat_stop(&repeat);
        }
        retake();
        saver_tick();
        clis_service();
        bar_tick();
        monitor_tick();
        start_reap();
    }
}

static int run(void)
{
    if (start() < 0) {
        if (gpu >= 0)
            close(gpu);
        if (hello_q >= 0) {
            mq_close(hello_q);
            mq_unlink(WM_QUEUE);
        }
        return 1;
    }
    loop();
    start_end_all();
    clis_disconnect_all("the window manager quit");
    mq_close(hello_q);
    mq_unlink(WM_QUEUE);
    if (gpu >= 0)
        close(gpu);   // the last gpu fd: the card goes back to terminal mode
    if (gpu_plain >= 0)
        close(gpu_plain);
    return 0;
}

// ---- wm list -----------------------------------------------------------------

static int list(void)
{
    if (wm_connect() < 0) {
        fprintf(stderr, "wm: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    static wm_client_info c[WM_CLIENTS_MAX];
    static wm_window_info w[WM_WINDOWS_MAX];
    int nc, nw;
    if (wm_list(c, WM_CLIENTS_MAX, &nc, w, WM_WINDOWS_MAX, &nw) < 0) {
        fprintf(stderr, "wm: list: %s\n", strerror(errno));
        wm_disconnect();
        return 1;
    }
    for (int i = 0; i < nc && i < WM_CLIENTS_MAX; i++)
        printf("client %d%s: %d windows, %d images, %d fonts, .in %d, merged %u, dropped %u\n",
               c[i].pid, c[i].self ? " (this wm list)" : "", c[i].windows, c[i].images,
               c[i].fonts, c[i].in_fill, c[i].merged, c[i].dropped);
    for (int i = 0; i < nw && i < WM_WINDOWS_MAX; i++) {
        char owner[24] = "";
        if (w[i].owner_window != 0)
            snprintf(owner, sizeof owner, ", owner %d", w[i].owner_window);
        printf("window %d: client %d, %d,%d %ux%u%s%s%s%s%s%s%s%s%s \"%s\"\n", w[i].id,
               w[i].owner, w[i].r.x, w[i].r.y, w[i].r.w, w[i].r.h, w[i].popup ? ", popup" : "",
               w[i].focused ? ", focused" : "", w[i].motion ? ", motion" : "",
               w[i].menus ? ", menus" : "", w[i].minimized ? ", minimized" : "",
               w[i].maximized ? ", maximized" : "", w[i].fixed ? ", fixed" : "",
               w[i].modal ? ", modal" : "", owner, w[i].title);
    }
    wm_disconnect();
    return 0;
}

// ---- wm reload ---------------------------------------------------------------

static int reload(void)
{
    if (wm_connect() < 0) {
        fprintf(stderr, "wm: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    int r = wm_theme_reload() == 0 && wm_sync() == 0 ? 0 : 1;
    if (r != 0)
        fprintf(stderr, "wm: reload: %s\n", strerror(errno));
    wm_disconnect();
    return r;
}

// ---- wm clip -----------------------------------------------------------------

// stdin to EOF, up to WM_CLIP_MAX bytes: malloc'd, its length in *n; NULL
// and errno (EFBIG: more than that).
static char *read_stdin(size_t *n)
{
    char *buf = malloc(WM_CLIP_MAX + 1);
    if (buf == NULL)
        return NULL;
    size_t len = 0;
    while (len <= WM_CLIP_MAX) {
        ssize_t r = read(0, buf + len, WM_CLIP_MAX + 1 - len);
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0) {
            free(buf);
            return NULL;
        }
        if (r == 0)
            break;
        len += (size_t)r;
    }
    if (len > WM_CLIP_MAX) {
        free(buf);
        errno = EFBIG;
        return NULL;
    }
    *n = len;
    return buf;
}

// The words joined by one space: malloc'd, its length in *n.
static char *join_words(int argc, char **argv, size_t *n)
{
    size_t len = 0;
    for (int i = 0; i < argc; i++)
        len += strlen(argv[i]) + 1;
    char *buf = malloc(len);
    if (buf == NULL)
        return NULL;
    size_t at = 0;
    for (int i = 0; i < argc; i++) {
        size_t k = strlen(argv[i]);
        memcpy(buf + at, argv[i], k);
        at += k;
        buf[at++] = ' ';
    }
    *n = at > 0 ? at - 1 : 0;
    return buf;
}

// argv: what follows "clip" (argc words).
static int clip(int argc, char **argv)
{
    if (argc > 0 && strcmp(argv[0], "set") != 0
        && !(argc == 1 && strcmp(argv[0], "clear") == 0)) {
        fprintf(stderr, "usage: wm clip [set [WORDS...] | clear]\n");
        return 2;
    }
    if (wm_connect() < 0) {
        fprintf(stderr, "wm: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    const char *what = "get";
    int r = 0;
    if (argc == 0) {
        size_t n;
        char *text = wm_clip_get(NULL, &n);
        if (text == NULL)
            r = -1;
        else if (fwrite(text, 1, n, stdout) != n || fflush(stdout) != 0)
            what = "stdout", r = -1;
        free(text);
    } else if (strcmp(argv[0], "clear") == 0) {
        what = "clear";
        r = wm_clip_set(WM_CLIP_TEXT, NULL, 0);
    } else {
        size_t n = 0;
        char *text = argc > 1 ? join_words(argc - 1, argv + 1, &n) : read_stdin(&n);
        what = argc > 1 ? "set" : "stdin";
        if (text == NULL) {
            r = -1;
        } else {
            what = "set";
            r = wm_clip_set(WM_CLIP_TEXT, text, n);
        }
        free(text);
    }
    if (r < 0)
        fprintf(stderr, "wm clip: %s: %s\n", what, strerror(errno));
    wm_disconnect();
    return r < 0 ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "list") == 0)
        return list();
    if (argc == 2 && strcmp(argv[1], "reload") == 0)
        return reload();
    if (argc >= 2 && strcmp(argv[1], "clip") == 0)
        return clip(argc - 2, argv + 2);
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) {
            wm_verbose = true;
        } else if (strcmp(argv[i], "-s") == 0) {
            wm_session = true;
        } else {
            fprintf(stderr, "usage: wm [-v] [-s] | wm list | wm reload | wm clip [set [WORDS...] | clear]\n");
            return 2;
        }
    }
    return run();
}
