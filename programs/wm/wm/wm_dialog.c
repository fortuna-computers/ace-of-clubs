// The WM's own dialogs (wm.h; task 9.1.2): the Start menu's confirmations
// and About. A dialog is a normal window with a frame (the clients' look,
// wm_frame_draw), kept out of the window table like the bar's windows: its
// events come here from wm.c. It is centered below the bar, the user may
// move it by its title bar (zone set WM_FRAME_DIALOG), not resize it.
#include "wm.h"
#include "wm_dialog_size.h"

#include <stdio.h>
#include <string.h>

#define LINES_MAX 8
#define PAD 8                          // around the text and the buttons

static struct {
    uint16_t id;                       // 0: none open
    wm_rect outer;
    char title[WM_TITLE_MAX + 1];
    char text[LINES_MAX][64];          // the message lines, copied
    int n;
    const char *cancel, *ok;           // NULL ok: no buttons
    void (*on_ok)(void);
    int pressed;                       // the button held down: 0 cancel, 1 ok, -1 none
    int image_slot;                    // the picture left of the text (< 0: none) and its size
    uint16_t image_w, image_h;
    int text_x, text_y;                // where the text starts in the client part
} d = { .pressed = -1, .image_slot = -1 };

static int font_w(void)
{
    return wm_font_w(wm_theme_now.font);
}

static int font_h(void)
{
    return wm_font_h(wm_theme_now.font);
}

static int buttons(void)
{
    return (d.cancel != NULL) + (d.ok != NULL);
}

static int button_w(void)
{
    int a = d.cancel != NULL ? wm_menu_chars(d.cancel) : 0;
    int b = d.ok != NULL ? wm_menu_chars(d.ok) : 0;
    return ((a > b ? a : b) + 4) * font_w();
}

static int button_h(void)
{
    return font_h() + 8;
}

static int row_h(void)
{
    return font_h() + 4;
}

// The client part's size, and where the text starts.
static void client_size(int *w, int *h)
{
    int chars = 0;
    for (int i = 0; i < d.n; i++) {
        int c = wm_menu_chars(d.text[i]);
        chars = c > chars ? c : chars;
    }
    wm_dialog_in in = {
        .font_w = font_w(), .row_h = row_h(), .chars = chars, .lines = d.n, .pad = PAD,
        .title_w = wm_menu_chars(d.title) * font_w() + wm_bar_h() + 2 * PAD,
        .image_w = d.image_w, .image_h = d.image_h,
    };
    if (buttons() > 0) {
        in.buttons_w = buttons() * (button_w() + PAD) + PAD;
        in.buttons_h = button_h() + PAD;
    }
    wm_dialog_out out;
    wm_dialog_size(&in, &out);
    *w = out.w;
    *h = out.h;
    d.text_x = out.text_x;
    d.text_y = out.text_y;
}

// Button i's rectangle in the client part (0 cancel, 1 ok: right-aligned,
// ok left of cancel when there are both).
static wm_rect button(int i)
{
    wm_rect c = win_client(&(win_t){ .outer = d.outer, .insets = wm_frame_insets() });
    int bw = button_w(), bh = button_h();
    // OK first, Cancel last, as the programs' dialogs (ui_msgbox.c).
    int x = c.w - PAD - bw - (i == 1 && d.cancel != NULL ? bw + PAD : 0);
    return (wm_rect){ (int16_t)x, (int16_t)(c.h - PAD - bh), (uint16_t)bw, (uint16_t)bh };
}

static void draw(void)
{
    const wm_theme *t = &wm_theme_now;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_set_target, d.id, FC_PART_CLIENT);
    WM_CMD(c, fc_clear, t->menu);
    if (d.image_slot >= 0)
        WM_CMD(c, fc_image, PAD, PAD, (uint16_t)d.image_slot);
    for (int i = 0; i < d.n; i++)
        WM_CMD(c, fc_text, (int16_t)d.text_x, (int16_t)(d.text_y + i * row_h()), t->font, t->menu_text,
               FC_TRANSPARENT, d.text[i], (uint16_t)strlen(d.text[i]));
    for (int i = 0; i < 2; i++) {
        const char *label = i == 0 ? d.cancel : d.ok;
        if (label == NULL)
            continue;
        wm_rect b = button(i);
        bool lit = d.pressed == i;
        WM_CMD(c, fc_rect, b.x, b.y, b.w, b.h, lit ? t->highlight : t->menu, true);
        WM_CMD(c, fc_rect, b.x, b.y, b.w, b.h, t->edge, false);
        if (i == 1 || d.ok == NULL)   // the default (Enter): a second outline
            WM_CMD(c, fc_rect, (int16_t)(b.x + 1), (int16_t)(b.y + 1), (uint16_t)(b.w - 2),
                   (uint16_t)(b.h - 2), t->edge, false);
        int tx = b.x + (b.w - wm_menu_chars(label) * font_w()) / 2;
        WM_CMD(c, fc_text, (int16_t)tx, (int16_t)(b.y + 4), t->font,
               lit ? t->highlight_text : t->menu_text, FC_TRANSPARENT, label,
               (uint16_t)strlen(label));
    }
    wm_cmd_flush(&c);
}

static void draw_frame(void)
{
    wm_frame_draw(d.id, d.outer, d.title, wm_focus == d.id, WM_FRAME_DIALOG);
}

bool dialog_open(const char *title, const char *const lines[], int n, const char *cancel,
                 const char *ok, void (*on_ok)(void), uint16_t image_w, uint16_t image_h,
                 int image_slot)
{
    if (d.id != 0) {
        wm_debug("dialog \"%s\" ignored: \"%s\" is open", title, d.title);
        return false;
    }
    uint16_t id = win_new_id();
    if (id == 0) {
        wm_log("no window id left for the dialog \"%s\"", title);
        return false;
    }
    snprintf(d.title, sizeof d.title, "%s", title);
    d.n = n < LINES_MAX ? n : LINES_MAX;
    for (int i = 0; i < d.n; i++)
        snprintf(d.text[i], sizeof d.text[i], "%s", lines[i]);
    d.cancel = cancel;
    d.ok = ok;
    d.on_ok = on_ok;
    d.pressed = -1;
    d.image_slot = image_slot;
    d.image_w = image_slot >= 0 ? image_w : 0;
    d.image_h = image_slot >= 0 ? image_h : 0;
    int cw, ch;
    client_size(&cw, &ch);
    FcInsets in = wm_frame_insets();
    int w = cw + in.left + in.right, h = ch + in.top + in.bottom;
    int x = (wm_screen_now.width - w) / 2, y = (wm_screen_now.height - h) / 2;
    if (y < wm_bar_h())
        y = wm_bar_h();
    d.outer = (wm_rect){ (int16_t)(x > 0 ? x : 0), (int16_t)y, (uint16_t)w, (uint16_t)h };
    d.id = id;
    FcWindow fw = { .id = id, .x = d.outer.x, .y = d.outer.y, .w = d.outer.w, .h = d.outer.h,
                    .background = wm_theme_now.menu, .insets = in };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_create_window, &fw);
    WM_CMD(c, fc_window_zone_set, id, WM_FRAME_DIALOG);
    WM_CMD(c, fc_set_focus, id);
    wm_cmd_flush(&c);
    wm_debug("dialog \"%s\" open (window %u)", d.title, id);
    return true;
}

bool dialog_owns(uint16_t id)
{
    return id != 0 && id == d.id;
}

static void finish(bool confirmed)
{
    if (d.id == 0)
        return;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_destroy_window, d.id);
    wm_cmd_flush(&c);
    wm_debug("dialog \"%s\" %s", d.title, confirmed ? "confirmed" : "closed");
    d.id = 0;
    void (*on_ok)(void) = d.on_ok;
    if (confirmed && on_ok != NULL)
        on_ok();
}

void dialog_exposed(const FcEvent *ev)
{
    // Not "count == 0 only": the card sends the parts' exposes in one run
    // (client count 4, frame 3..0), so the last one (count 0) is a frame's
    // and the client part would never be drawn (16.31).
    if (ev->part == FC_PART_CLIENT)
        draw();
    else
        draw_frame();
}

// Which button (0, 1) holds client point (x, y); -1: none.
static int button_at(int x, int y)
{
    for (int i = 0; i < 2; i++) {
        if ((i == 0 ? d.cancel : d.ok) == NULL)
            continue;
        wm_rect b = button(i);
        if (x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h)
            return i;
    }
    return -1;
}

void dialog_mouse(const FcEvent *ev)
{
    if (ev->type != FC_EV_MOUSE_BUTTON || ev->part != FC_PART_CLIENT
        || ev->mouse_button.button != FC_BUTTON_LEFT)
        return;
    int at = button_at(ev->mouse_button.x, ev->mouse_button.y);
    if (ev->pressed) {
        d.pressed = at;
        if (at >= 0)
            draw();
        return;
    }
    int was = d.pressed;
    d.pressed = -1;
    if (was >= 0 && was == at)
        finish(at == 1);
    else if (was >= 0)
        draw();
}

void dialog_key(const FcEvent *ev)
{
    if (!ev->pressed)
        return;
    uint8_t hid = ev->key.hid;
    if (hid == WM_HID_ENTER || hid == WM_HID_KP_ENTER)
        finish(true);
    else if (hid == WM_HID_ESC)
        finish(false);
}

void dialog_frame_button(const FcEvent *ev)
{
    if (ev->frame_button.button == 0 && !ev->pressed && ev->frame_button.inside)
        finish(false);
}

void dialog_configured(uint16_t id, wm_rect outer)
{
    if (!dialog_owns(id))
        return;
    if (outer.y < wm_bar_h()) {   // dragged into the bar's strip: back below it
        outer.y = (int16_t)wm_bar_h();
        wm_cmd c = { 0 };
        WM_CMD(c, fc_configure_window, id, outer.x, outer.y, outer.w, outer.h);
        wm_cmd_flush(&c);
    }
    d.outer = outer;
}

void dialog_focus_changed(void)
{
    if (d.id != 0)
        draw_frame();
}

void dialog_lost(void)
{
    d.id = 0;
}

void dialog_close(void)
{
    finish(false);
}
