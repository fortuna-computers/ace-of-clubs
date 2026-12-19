// The form fields of an HTML page as widgets (task 14.3g; view_form.h).
#include "view_form.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_internal.h"
#include "ui_view.h"

#define NOT_SUPPORTED "(not supported)"

static void on_event(ui_widget *c, int event, void *arg, void *user);

// ---- Creating the widgets --------------------------------------------------------------

static bool is_focus(ui_widget *c)
{
    return ui__root(c)->win->focus == c;
}

static ui_widget *new_pane(ui_widget *parent)
{
    ui_widget *p = ui_widget_new(parent, ui_default_proc, 0, 0, 0, 0, 0);
    if (p != NULL)
        p->see_through = true;     // the page's text under it keeps the mouse
    return p;
}

// The radio group for (form, name): an existing one, else a new one. -1: no memory.
static int group_for(ui_view_forms *F, const ui_view_field *f)
{
    int g = -1;
    if (f->name[0] != '\0')
        for (int i = 0; i < F->ngroups; i++)
            if (F->groups[i].form == f->form && strcmp(F->groups[i].name, f->name) == 0) {
                g = i;
                break;
            }
    if (g < 0) {
        void *p = realloc(F->groups, (size_t)(F->ngroups + 1) * sizeof *F->groups);
        if (p == NULL)
            return -1;
        F->groups = p;
        g = F->ngroups++;
        F->groups[g] = (ui_view_group){ .form = f->form, .name = f->name };
    }
    if (F->groups[g].pane == NULL)
        F->groups[g].pane = new_pane(F->pane);
    return F->groups[g].pane != NULL ? g : -1;
}

static int selected_option(const ui_view_field *f)
{
    int sel = 0;
    for (int i = 0; i < f->noptions; i++)
        if (f->options[i].selected)
            sel = i;
    return sel;
}

// The widget for field i in parent, w x h px; NULL on failure (logged by the toolkit).
static ui_widget *make_widget(ui_widget *parent, const ui_view_field *f, const ui_view_form *form,
                              int w, int h)
{
    ui_widget *c = NULL;
    switch (f->kind) {
    case UI_VIEW_F_TEXT:
    case UI_VIEW_F_PASSWORD:
        c = ui_field_new(parent, 0, 0, w, h);
        if (c == NULL)
            break;
        ui_field_set_max_length(c, 0);
        if (f->kind == UI_VIEW_F_PASSWORD)
            ui_field_set_password(c, true);
        ui_widget_set_text(c, f->value);
        // maxlength counts characters; the field counts bytes (4 per character at most).
        if (f->maxlength > 0)
            ui_field_set_max_length(c, (size_t)f->maxlength * 4);
        break;
    case UI_VIEW_F_TEXTAREA:
        c = ui_area_new(parent, 0, 0, w, h, 0);
        if (c == NULL)
            break;
        ui_area_set_max_length(c, 0);
        ui_widget_set_text(c, f->value);
        if (f->maxlength > 0)
            ui_area_set_max_length(c, (size_t)f->maxlength * 4);
        break;
    case UI_VIEW_F_CHECK:
        c = ui_check_new(parent, 0, 0, w, h, "");
        if (c != NULL)
            ui_check_set(c, f->checked);
        break;
    case UI_VIEW_F_RADIO:
        c = ui_radio_new(parent, 0, 0, w, h, "");
        if (c != NULL && f->checked)
            ui_radio_set(c);     // in document order: the last checked one of a group wins
        break;
    case UI_VIEW_F_SELECT:
        c = ui_dropdown_new(parent, 0, 0, w, h);
        if (c == NULL)
            break;
        for (int i = 0; i < f->noptions; i++)
            ui_list_add(c, f->options[i].label, i);
        if (f->noptions > 0)
            ui_list_select(c, selected_option(f), true);
        break;
    case UI_VIEW_F_SUBMIT:
    case UI_VIEW_F_RESET:
    case UI_VIEW_F_BUTTON: {
        bool no = f->kind == UI_VIEW_F_SUBMIT && f->form >= 0 && form->multipart;
        c = ui_button_new(parent, 0, 0, w, h, no ? NOT_SUPPORTED : f->label);
        if (c != NULL && no)
            ui_widget_enable(c, false);
        break;
    }
    case UI_VIEW_F_UNSUPPORTED:
        c = ui_button_new(parent, 0, 0, w, h, NOT_SUPPORTED);
        if (c != NULL)
            ui_widget_enable(c, false);
        break;
    default:
        return NULL;
    }
    if (c != NULL && f->disabled)
        ui_widget_enable(c, false);
    return c;
}

static int make_field(ui_view_forms *F, const ui_view_fbox *b)
{
    int i = b->field;
    const ui_view_field *f = &F->doc->fields[i];
    ui_widget *parent = F->pane;
    int g = -1;
    if (f->kind == UI_VIEW_F_RADIO) {
        g = group_for(F, f);
        if (g < 0)
            return ENOMEM;
        parent = F->groups[g].pane;
    }
    int w = b->w > 0 ? b->w : 1, h = b->h > 0 ? b->h : 1;
    ui_widget *c = make_widget(parent, f, f->form >= 0 ? &F->doc->forms[f->form] : NULL, w, h);
    if (c == NULL)
        return f->kind == UI_VIEW_F_UNSUPPORTED || f->kind == UI_VIEW_F_HIDDEN ? 0 : ENOMEM;
    ui_widget_set_font(c, F->owner->font);
    ui_widget_set_user(c, (void *)(intptr_t)(i + 1));   // 0 is "no user"
    c->tab_as = F->owner;
    ui_on(c, UI_CLICKED, on_event, F);
    ui_on(c, UI_ACTIVATE, on_event, F);
    F->f[i].w = c;
    F->f[i].group = g;
    return 0;
}

int ui__forms_init(ui_view_forms *F, ui_widget *owner, const ui_view_model *doc,
                   const ui_view_layout *lay, const int *scroll)
{
    *F = (ui_view_forms){ .owner = owner, .doc = doc, .lay = lay, .scroll = scroll };
    F->pane = new_pane(owner);
    return F->pane != NULL ? 0 : -1;
}

void ui__forms_clear(ui_view_forms *F)
{
    for (int i = 0; i < F->ngroups; i++)
        if (F->groups[i].pane != NULL)
            ui_widget_destroy(F->groups[i].pane);
    for (int i = 0; i < F->nf; i++)
        if (F->f[i].w != NULL && F->f[i].group < 0)
            ui_widget_destroy(F->f[i].w);
    free(F->f);
    free(F->box);
    free(F->groups);
    F->f = NULL;
    F->box = NULL;
    F->groups = NULL;
    F->nf = F->ngroups = 0;
}

void ui__forms_free(ui_view_forms *F)
{
    free(F->f);
    free(F->box);
    free(F->groups);
    F->f = NULL;
    F->box = NULL;
    F->groups = NULL;
    F->nf = F->ngroups = 0;
}

int ui__forms_build(ui_view_forms *F)
{
    int n = F->doc->nfields;
    if (n > 0) {
        F->f = calloc((size_t)n, sizeof *F->f);
        F->box = calloc((size_t)n, sizeof *F->box);
        if (F->f == NULL || F->box == NULL) {
            ui__forms_clear(F);
            return ui__fail("ui_view", ENOMEM, "no memory for %d form fields", n);
        }
        F->nf = n;
        for (int i = 0; i < n; i++)
            F->f[i].group = -1;
    }
    int err = 0;
    for (int k = 0; k < F->lay->nfboxes; k++) {
        int e = make_field(F, &F->lay->fboxes[k]);
        if (e != 0)
            err = e;
    }
    if (err != 0)
        ui__fail("ui_view", err, "some form fields could not be created: %s", strerror(err));
    return err;
}

// ---- Placing ---------------------------------------------------------------------------

static void show(ui_widget *c, bool on)
{
    if (c->hidden == on)
        ui_widget_show(c, on);
}

static void move(ui_widget *c, int x, int y, int w, int h)
{
    if (c->x != x || c->y != y || c->w != w || c->h != h)
        ui_widget_move(c, x, y, w, h);
}

static bool in_view(const ui_view_forms *F, int y, int h)
{
    return h > 0 && y < *F->scroll + F->pane->h && y + h > *F->scroll;
}

void ui__forms_place(ui_view_forms *F)
{
    if (F->pane == NULL || F->nf == 0)
        return;
    int scroll = *F->scroll;
    for (int i = 0; i < F->nf; i++)
        F->box[i] = -1;
    for (int g = 0; g < F->ngroups; g++)
        F->groups[g].w = F->groups[g].h = 0;
    // The groups' bounding boxes (x2, y2 kept in w, h until the end).
    bool first[F->ngroups > 0 ? F->ngroups : 1];
    for (int g = 0; g < F->ngroups; g++)
        first[g] = true;
    for (int k = 0; k < F->lay->nfboxes; k++) {
        const ui_view_fbox *b = &F->lay->fboxes[k];
        ui_view_fw *fw = &F->f[b->field];
        if (fw->w == NULL)
            continue;
        F->box[b->field] = k;
        if (fw->group < 0 || b->w <= 0 || b->h <= 0)
            continue;
        ui_view_group *g = &F->groups[fw->group];
        if (first[fw->group]) {
            *g = (ui_view_group){ g->pane, g->form, g->name, b->x, b->y, b->x + b->w, b->y + b->h };
            first[fw->group] = false;
        } else {
            if (b->x < g->x) g->x = b->x;
            if (b->y < g->y) g->y = b->y;
            if (b->x + b->w > g->w) g->w = b->x + b->w;
            if (b->y + b->h > g->h) g->h = b->y + b->h;
        }
    }
    for (int g = 0; g < F->ngroups; g++) {
        ui_view_group *G = &F->groups[g];
        if (G->pane == NULL)
            continue;
        if (first[g]) {
            show(G->pane, false);
            continue;
        }
        G->w -= G->x;
        G->h -= G->y;
        bool vis = in_view(F, G->y, G->h);
        if (vis) {
            move(G->pane, G->x, G->y - scroll, G->w, G->h);
            show(G->pane, true);
        } else {
            show(G->pane, false);
        }
    }
    for (int i = 0; i < F->nf; i++) {
        ui_view_fw *fw = &F->f[i];
        if (fw->w == NULL)
            continue;
        int k = F->box[i];
        const ui_view_fbox *b = &F->lay->fboxes[k];
        if (b->w <= 0 || b->h <= 0) {
            show(fw->w, false);
            continue;
        }
        if (fw->group >= 0) {
            const ui_view_group *G = &F->groups[fw->group];
            move(fw->w, b->x - G->x, b->y - G->y, b->w, b->h);
            show(fw->w, true);
            continue;
        }
        if (in_view(F, b->y, b->h)) {
            move(fw->w, b->x, b->y - scroll, b->w, b->h);
            show(fw->w, true);
        } else if (!is_focus(fw->w)) {
            show(fw->w, false);
        } else {
            move(fw->w, b->x, b->y - scroll, b->w, b->h);   // kept, clipped by the pane
        }
    }
}

void ui__forms_view(ui_view_forms *F, int x, int y, int w, int h)
{
    if (F->pane == NULL)
        return;
    move(F->pane, x, y, w, h);
    ui__forms_place(F);
}

void ui__forms_set_font(ui_view_forms *F, int font)
{
    for (int i = 0; i < F->nf; i++)
        if (F->f[i].w != NULL)
            ui_widget_set_font(F->f[i].w, font);
}

int ui__forms_focused(const ui_view_forms *F)
{
    for (int i = 0; i < F->nf; i++)
        if (F->f[i].w != NULL && is_focus(F->f[i].w))
            return i;
    return -1;
}

bool ui__forms_focus(ui_view_forms *F, int field)
{
    if (field < 0 || field >= F->nf || F->f[field].w == NULL)
        return false;
    ui_widget *c = F->f[field].w;
    show(c, true);
    return ui_widget_focus(c) == 0;
}

// ---- Submit and reset --------------------------------------------------------------------

typedef struct { char *p; size_t n, cap; bool oom; } sbuf;

static void put(sbuf *b, const char *s, size_t n)
{
    if (b->oom)
        return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 128;
        while (cap < b->n + n + 1)
            cap *= 2;
        char *p = realloc(b->p, cap);
        if (p == NULL) {
            b->oom = true;
            return;
        }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}

// application/x-www-form-urlencoded: letters, digits and *-._ as they are, a space as
// '+', a line break as CRLF, every other byte as %XX.
static void put_enc(sbuf *b, const char *s)
{
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || c == '*' || c == '-' || c == '.' || c == '_')
            put(b, s, 1);
        else if (c == ' ')
            put(b, "+", 1);
        else if (c == '\n')
            put(b, "%0D%0A", 6);
        else {
            char t[4];
            snprintf(t, sizeof t, "%%%02X", c);
            put(b, t, 3);
        }
    }
}

static void put_pair(sbuf *b, const char *name, const char *value)
{
    if (b->n > 0)
        put(b, "&", 1);
    put_enc(b, name);
    put(b, "=", 1);
    put_enc(b, value);
}

// The value field i sends, or NULL when it sends nothing. A field with no widget
// sends what the document says.
static const char *field_value(const ui_view_forms *F, int i, int pressed)
{
    const ui_view_field *f = &F->doc->fields[i];
    ui_widget *c = F->f[i].w;
    switch (f->kind) {
    case UI_VIEW_F_TEXT:
    case UI_VIEW_F_PASSWORD:
    case UI_VIEW_F_TEXTAREA:
        return c != NULL ? ui_widget_text(c) : f->value;
    case UI_VIEW_F_HIDDEN:
        return f->value;
    case UI_VIEW_F_CHECK:
    case UI_VIEW_F_RADIO: {
        bool on = c != NULL ? (f->kind == UI_VIEW_F_CHECK ? ui_check_get(c) : ui_radio_get(c))
                            : f->checked;
        return on ? f->value : NULL;
    }
    case UI_VIEW_F_SELECT: {
        int s = c != NULL ? ui_list_selected(c) : f->noptions > 0 ? selected_option(f) : -1;
        return s >= 0 && s < f->noptions ? f->options[s].value : NULL;
    }
    case UI_VIEW_F_SUBMIT:
        return i == pressed ? f->value : NULL;
    default:
        return NULL;
    }
}

static int first_submit(const ui_view_forms *F, int form)
{
    for (int i = 0; i < F->doc->nfields; i++) {
        const ui_view_field *f = &F->doc->fields[i];
        if (f->form == form && f->kind == UI_VIEW_F_SUBMIT && !f->disabled)
            return i;
    }
    return -1;
}

// pressed: the submit button that counts as pressed (-1: none).
static void submit(ui_view_forms *F, int form, int pressed)
{
    if (form < 0)
        return;
    const ui_view_form *fm = &F->doc->forms[form];
    if (fm->multipart) {
        ui__fail("ui_view", ENOTSUP, "form \"%s\": multipart/form-data is not supported", fm->action);
        return;
    }
    sbuf b = { 0 };
    for (int i = 0; i < F->doc->nfields; i++) {
        const ui_view_field *f = &F->doc->fields[i];
        if (f->form != form || f->disabled || f->name[0] == '\0')
            continue;
        const char *v = field_value(F, i, pressed);
        if (v != NULL)
            put_pair(&b, f->name, v);
    }
    if (b.oom) {
        free(b.p);
        ui__fail("ui_view", ENOMEM, "form \"%s\": no memory to encode the data", fm->action);
        return;
    }
    ui_view_submit sub = { .action = fm->action, .method = fm->method == UI_VIEW_POST ? "POST" : "GET",
                         .data = b.p != NULL ? b.p : "", .data_len = b.n };
    ui_emit(F->owner, UI_FORM, &sub);   // the program may replace the page: touch nothing after
    free(b.p);
}

// Back to the values the HTML gave: the form's widgets are made again (a radio group
// cannot be cleared, so all of them are), in document order.
static void reset(ui_view_forms *F, int form)
{
    if (form < 0)
        return;
    int focus = ui__forms_focused(F);
    for (int g = 0; g < F->ngroups; g++)
        if (F->groups[g].form == form && F->groups[g].pane != NULL) {
            ui_widget_destroy(F->groups[g].pane);
            F->groups[g].pane = NULL;
        }
    for (int i = 0; i < F->nf; i++) {
        if (F->doc->fields[i].form != form || F->f[i].w == NULL)
            continue;
        if (F->f[i].group < 0)
            ui_widget_destroy(F->f[i].w);
        F->f[i].w = NULL;
        F->f[i].group = -1;
    }
    for (int k = 0; k < F->lay->nfboxes; k++)
        if (F->doc->fields[F->lay->fboxes[k].field].form == form)
            make_field(F, &F->lay->fboxes[k]);
    ui__forms_place(F);
    if (focus >= 0 && F->doc->fields[focus].form == form)
        ui__forms_focus(F, focus);
}

static void on_event(ui_widget *c, int event, void *arg, void *user)
{
    (void)arg;
    ui_view_forms *F = user;
    int i = (int)(intptr_t)ui_widget_user(c) - 1;
    if (i < 0 || i >= F->nf)
        return;
    const ui_view_field *f = &F->doc->fields[i];
    if (event == UI_CLICKED) {
        if (f->kind == UI_VIEW_F_SUBMIT)
            submit(F, f->form, i);
        else if (f->kind == UI_VIEW_F_RESET)
            reset(F, f->form);
    } else if (event == UI_ACTIVATE && (f->kind == UI_VIEW_F_TEXT || f->kind == UI_VIEW_F_PASSWORD)) {
        submit(F, f->form, first_submit(F, f->form));
    }
}
