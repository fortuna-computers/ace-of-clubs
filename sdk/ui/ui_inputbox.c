// Input box (ui.h, task 9.2.12b): a prompt, a text field and OK/Cancel in a
// dialog. Shares its helpers (wrap, buttons, the tag child) with ui_msgbox.c.
#include "ui_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELD_CELLS 30
#define DEFAULT_LIMIT 255   // the field's own default (ui.h)

// The box, its field limited to limit bytes (set before the initial text,
// which may be longer than the field's default).
static ui_window *box_new(const char *fn, ui_window *owner, const char *title,
                          const char *prompt, const char *initial, unsigned flags, size_t limit,
                          ui_cb cb, void *user)
{
    if (initial == NULL)
        initial = "";
    if (prompt != NULL && !ui__utf8_valid(prompt)) {
        ui__fail(fn, EINVAL, "invalid UTF-8 in the prompt");
        return NULL;
    }
    if (!ui__utf8_valid(initial)) {
        ui__fail(fn, EINVAL, "invalid UTF-8 in the initial text");
        return NULL;
    }
    if ((flags & ~(unsigned)UI_IB_PASSWORD) != 0) {
        ui__fail(fn, EINVAL, "flags 0x%x", flags);
        return NULL;
    }

    int cw = 7, ch = 14;   // the window's font: 0
    ui__font_cell(0, &cw, &ch);
    int max_w = ui__box_max_width();
    int lines = 0, widest = 0;
    char *wrapped = NULL;
    if (prompt != NULL && *prompt != '\0') {
        wrapped = ui__box_wrap(prompt, cw, max_w, &lines, &widest);
        if (wrapped == NULL)
            return NULL;
    }
    int fw = widest > FIELD_CELLS * cw ? widest : FIELD_CELLS * cw;
    fw = fw > max_w ? max_w : fw;
    int fh = ch + 6;
    static const char *const labels[2] = { "OK", "Cancel" };
    int bw = ui__box_button_w(labels, 2, cw), bh = ch + 8;
    int row_w = 2 * bw + UI_BOX_GAP;
    int w = (fw > row_w ? fw : row_w) + 2 * UI_BOX_MARGIN;
    int prompt_h = lines * ch + (lines > 0 ? UI_BOX_GAP : 0);
    int h = UI_BOX_MARGIN + prompt_h + fh + UI_BOX_GAP + bh + UI_BOX_MARGIN;

    ui_window *box = ui_dialog_new(owner, title, w, h, 0);
    if (box == NULL) {
        free(wrapped);
        return NULL;
    }
    ui_widget *field = NULL;
    bool ok = ui__box_tag_new(box, NULL) != NULL;
    if (ok && lines > 0)
        ok = ui_label_new(box, UI_BOX_MARGIN, UI_BOX_MARGIN, widest, lines * ch, wrapped) != NULL;
    free(wrapped);
    if (ok) {
        field = ui_field_new(box, UI_BOX_MARGIN, UI_BOX_MARGIN + prompt_h, fw, fh);
        ok = field != NULL;
    }
    if (ok) {
        ui_widget *tag = box->first;
        *(ui_widget **)ui_widget_data(tag) = field;
        ok = ui_field_set_password(field, flags & UI_IB_PASSWORD) == 0 &&
             ui_field_set_max_length(field, limit) == 0 &&
             ui_widget_set_text(field, initial) == 0 &&
             ui_field_select(field, 0, strlen(initial)) == 0;
    }
    ui_widget *okb = NULL, *cancel = NULL;
    int by = h - UI_BOX_MARGIN - bh;
    if (ok) {
        int x = w - UI_BOX_MARGIN - row_w;
        okb = ui__box_button(box, "OK", UI_ID_OK, x, by, bw, bh);
        cancel = ui__box_button(box, "Cancel", UI_ID_CANCEL, x + bw + UI_BOX_GAP, by, bw, bh);
        ok = okb != NULL && cancel != NULL;
    }
    if (ok) {
        ui_window_set_default(box, okb);
        ui_window_set_cancel(box, cancel);
        ui_widget_focus(field);
        if (cb != NULL)
            ok = ui_on(box, UI_DIALOG_DONE, cb, user) == 0;
    }
    if (!ok) {
        int err = errno;
        ui_widget_destroy(box);
        errno = err;
        return NULL;
    }
    return box;
}

ui_window *ui_input_box(ui_window *owner, const char *title, const char *prompt,
                        const char *initial, unsigned flags, ui_cb cb, void *user)
{
    return box_new("ui_input_box", owner, title, prompt, initial, flags, DEFAULT_LIMIT, cb,
                   user);
}

const char *ui_input_box_text(ui_window *box)
{
    if (!ui__alive(box, "ui_input_box_text"))
        return NULL;
    ui_widget *field = box->win != NULL ? ui__box_tag_field(box) : NULL;
    if (field == NULL) {
        ui__fail("ui_input_box_text", EINVAL, "not an input box");
        return NULL;
    }
    return ui_widget_text(field);
}

// The blocking form's hook: the text is copied while the box still exists.
typedef struct {
    char *buf;
    size_t size;
} run_dest;

static void copy_out(ui_widget *box, int event, void *arg, void *user)
{
    (void)event;
    run_dest *d = user;
    if (*(int *)arg != UI_ID_OK)
        return;
    const char *text = ui_input_box_text(box);
    if (text != NULL)
        snprintf(d->buf, d->size, "%s", text);   // fits: the field's limit is size - 1
}

int ui_input_box_run(ui_window *owner, const char *title, const char *prompt,
                     const char *initial, unsigned flags, char *buf, size_t size)
{
    if (buf == NULL || size < 2)
        return ui__fail("ui_input_box_run", EINVAL, "buffer of %zu bytes", size);
    if (initial != NULL && strlen(initial) > size - 1)
        return ui__fail("ui_input_box_run", EINVAL, "initial text longer than %zu bytes",
                        size - 1);
    run_dest dest = { buf, size };
    ui_window *box = box_new("ui_input_box_run", owner, title, prompt, initial, flags, size - 1,
                             copy_out, &dest);
    if (box == NULL)
        return -1;
    return ui_dialog_run(box);
}
