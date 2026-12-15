// The code editor widget's side of vi mode (9.2.19c3): owns the engine
// (code_vi.c), feeds it the keys, copies its cursor, selection and edits
// into the widget's state and tells the program what changed. The engine
// stays pure; everything about the widget, the clipboard and events is here.
#include "code_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_vi.h"

struct code_vi_host {
    code_vi vi;
    bool z;                      // a 'z' was typed: the next key is a fold command
    char *clip;                  // what the widget last put on the clipboard
    char *cmd;                   // a ':' command waiting to go to the program
    ui_code_vi_mode shown_mode;  // the status last emitted
    char shown_cmd[256];
    int shown_cc;
    char shown_msg[80];
};

// ---- Hooks ---------------------------------------------------------------------------

static void hook_yank(void *u, const char *text, bool linewise)
{
    code_vi_host *h = u;
    (void)linewise;
    char *copy = strdup(text);
    if (copy == NULL) {
        code__out_of_memory();
        return;
    }
    free(h->clip);
    h->clip = copy;
    ui_clip_set_text(text, strlen(text));   // too big (EFBIG) is logged; the register still has it
}

// Another client's clipboard text wins over the register; our own is the register.
static char *hook_paste(void *u, bool *linewise)
{
    code_vi_host *h = u;
    char *t = ui_clip_text();
    if (t == NULL || t[0] == '\0' || (h->clip != NULL && strcmp(t, h->clip) == 0)) {
        free(t);
        return NULL;
    }
    *linewise = false;
    return t;
}

// Held until the key is done: the program may edit the text in its handler.
static void hook_command(void *u, const char *cmd)
{
    code_vi_host *h = u;
    char *copy = strdup(cmd);
    if (copy == NULL) {
        code__out_of_memory();
        return;
    }
    free(h->cmd);
    h->cmd = copy;
}

static void setup(code_view *v, code_vi_host *h)
{
    code_vi_init(&h->vi);
    h->vi.buf = v->buf;
    h->vi.yank = hook_yank;
    h->vi.paste = hook_paste;
    h->vi.command = hook_command;
    h->vi.user = h;
    h->vi.skip_user = v;
}

// ---- Status --------------------------------------------------------------------------

static void fill_status(const code_vi_host *h, ui_code_vi_info *s)
{
    s->mode = (ui_code_vi_mode)h->vi.mode;
    s->cmdline = h->vi.cmdline;
    s->cmd_cursor = h->vi.cmd_cursor;
    s->message = h->vi.message;
}

// Tell the program when mode, command line or message differ from the last
// time (or always, force).
static void status_sync(ui_widget *w, code_vi_host *h, bool force)
{
    ui_code_vi_info s;
    fill_status(h, &s);
    if (!force && s.mode == h->shown_mode && s.cmd_cursor == h->shown_cc
        && strcmp(s.cmdline, h->shown_cmd) == 0 && strcmp(s.message, h->shown_msg) == 0)
        return;
    h->shown_mode = s.mode;
    h->shown_cc = s.cmd_cursor;
    memcpy(h->shown_cmd, s.cmdline, sizeof h->shown_cmd);
    memcpy(h->shown_msg, s.message, sizeof h->shown_msg);
    ui_emit(w, UI_CODE_VI_STATUS, &s);
}

// ---- The program's calls -------------------------------------------------------------

int code__vi_set(ui_widget *w, code_view *v, bool on)
{
    if (on && v->vh == NULL) {
        code_vi_host *h = calloc(1, sizeof *h);
        if (h == NULL) {
            code__out_of_memory();
            return -1;
        }
        setup(v, h);
        v->vh = h;
        v->cur = v->anchor = code_vi__last_char(v->buf, v->cur);
        ui_widget_invalidate(w);
        status_sync(w, h, true);
    } else if (!on && v->vh != NULL) {
        code__vi_free(v);
        ui_widget_invalidate(w);
        ui_code_vi_info s = { UI_CODE_VI_NORMAL, "", 1, "" };
        ui_emit(w, UI_CODE_VI_STATUS, &s);
    }
    return 0;
}

void code__vi_free(code_view *v)
{
    code_vi_host *h = v->vh;
    if (h == NULL)
        return;
    code_vi_free(&h->vi);
    free(h->clip);
    free(h->cmd);
    free(h);
    v->vh = NULL;
}

// The text was replaced: whatever the engine held (a session, a count) is stale.
void code__vi_reset(ui_widget *w, code_view *v)
{
    code_vi_host *h = v->vh;
    if (h == NULL)
        return;
    code_vi_free(&h->vi);
    setup(v, h);
    v->cur = v->anchor = code_vi__last_char(v->buf, v->cur);
    h->z = false;
    status_sync(w, h, false);
}

int code__vi_status(const code_view *v, ui_code_vi_info *s)
{
    if (v->vh == NULL) {
        *s = (ui_code_vi_info){ UI_CODE_VI_NORMAL, "", 1, "" };
        return 0;
    }
    fill_status(v->vh, s);
    return 0;
}

void code__vi_status_sync(ui_widget *w, code_view *v)
{
    if (v->vh != NULL)
        status_sync(w, v->vh, false);
}

// ---- Queries for drawing and the mouse ------------------------------------------------

int code__vi_is_cmdline(const code_view *v)
{
    return v->vh->vi.mode == CODE_VI_CMDLINE;
}

bool code__vi_is_visual(const code_view *v)
{
    code_vi_mode m = v->vh->vi.mode;
    return m == CODE_VI_VISUAL || m == CODE_VI_VISUAL_LINE;
}

bool code__vi_insertish(const code_view *v)
{
    code_vi_mode m = v->vh->vi.mode;
    return m == CODE_VI_INSERT || m == CODE_VI_REPLACE;
}

// 0: the bar, 1: a block, 2: an underline.
int code__vi_shape(const code_view *v)
{
    switch (v->vh->vi.mode) {
    case CODE_VI_INSERT:
        return 0;
    case CODE_VI_REPLACE:
        return 2;
    default:
        return 1;
    }
}

ui_code_pos code__vi_clamp(const code_view *v, ui_code_pos p)
{
    return code_vi__last_char(v->buf, p);
}

// The visual selection as the widget draws it: vi's is inclusive of the
// cursor's character, the widget's ranges end before theirs.
bool code__vi_vsel(const code_view *v, ui_code_pos *a, ui_code_pos *b)
{
    if (v->vh == NULL)
        return false;
    code_vi_mode m = v->vh->vi.mode;
    if (m != CODE_VI_VISUAL && m != CODE_VI_VISUAL_LINE)
        return false;
    bool fwd = code_buf_cmp(v->anchor, v->cur) <= 0;
    ui_code_pos lo = fwd ? v->anchor : v->cur, hi = fwd ? v->cur : v->anchor;
    if (m == CODE_VI_VISUAL_LINE) {
        lo.col = 0;
        hi.col = code_vi__line_len(v->buf, hi.line);
    } else if (hi.col < code_vi__line_len(v->buf, hi.line)) {
        hi = code_buf_next(v->buf, hi);
    }
    *a = lo;
    *b = hi;
    return true;
}

// A click or drag in normal mode: back to plain normal mode (drops a count
// or operator and a visual selection), or into visual mode.
void code__vi_enter(code_view *v, bool visual)
{
    code_vi *vi = &v->vh->vi;
    vi->mode = visual ? CODE_VI_VISUAL : CODE_VI_NORMAL;
    vi->op = 0;
    vi->prefix = 0;
    vi->count = vi->count2 = 0;
    v->vh->z = false;
}

// ---- Keys ----------------------------------------------------------------------------

// After a z: c closes, o opens, a toggles the fold at the cursor; M closes all, R opens all.
static void fold_key(ui_widget *w, code_view *v, uint32_t ch)
{
    if (!v->folding)
        return;
    code_snap snap;
    code__snap(v, &snap);
    switch (ch) {
    case 'c':
        code__fold_cursor(w, v, true);
        break;
    case 'o':
        code__fold_cursor(w, v, false);
        break;
    case 'a':
        code__fold_cursor(w, v, !ui_code_folded(w, v->cur.line));
        break;
    case 'M':
    case 'R':
        ui_code_fold_all(w, ch == 'M');
        break;
    }
    code__finish(w, v, &snap);
}

int code__vi_key(ui_widget *w, code_view *v, const ui_key *k)
{
    code_vi_host *h = v->vh;
    code_vi *vi = &h->vi;
    if (h->z) {
        h->z = false;
        if (k->hid >= 0xE0 && k->hid <= 0xE7)   // a lone modifier
            h->z = true;
        else
            fold_key(w, v, k->mods & ~UI_MOD_SHIFT ? 0 : k->ch);
        return 1;
    }
    if (vi->mode == CODE_VI_NORMAL && k->mods == 0 && k->ch == 'z') {
        h->z = true;
        return 1;
    }
    code_snap snap;
    code__snap(v, &snap);
    int rows = code__vis_rows(w, v);
    vi->cursor = v->cur;
    vi->anchor = v->anchor;
    vi->page_rows = rows > 1 ? rows - 1 : 1;
    vi->tab_width = v->tab_w;
    vi->spaces = v->spaces;
    vi->skip = code_syn_lang(v->syn) != NULL ? code__bracket_skip : NULL;
    int r = code_vi_key(vi, k->hid, k->mods, k->ch);
    if (r == 0) {
        status_sync(w, h, false);   // the message was cleared
        return 0;
    }
    v->cur = vi->cursor;
    v->anchor = vi->anchor;
    v->goal = -1;
    bool moved = code__finish(w, v, &snap);
    bool changed = vi->changed;
    char *cmd = h->cmd;
    h->cmd = NULL;
    // From the first emit on, h and vi may be gone: a handler can turn vi off
    // (ui_code_set_vi(false) frees the host), so go through v->vh again.
    if (changed)
        ui_emit(w, UI_CHANGED, NULL);
    if (moved || changed)
        ui_emit(w, UI_CODE_CURSOR, NULL);
    code__vi_status_sync(w, v);
    if (cmd != NULL) {   // last: the program may close the window on it
        if (ui_emit(w, UI_CODE_COMMAND, cmd) == 0 && v->vh != NULL) {
            snprintf(v->vh->vi.message, sizeof v->vh->vi.message, "Not an editor command: %.50s",
                     cmd);
            code__vi_status_sync(w, v);
        }
        free(cmd);
    }
    return 1;
}
