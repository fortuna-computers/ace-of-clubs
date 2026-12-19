// The form fields of an HTML page as real widgets (task 17.3f, from 14.3g). view_form.c keeps
// one child widget per laid-out field box inside a "pane" that covers the Markdown
// view's text area (so the children are clipped to it), moves them with the scroll,
// and turns a submit into UI_FORM. ui_view.c owns one ui_view_forms and calls these.
#pragma once

#include "view_internal.h"
#include "ui.h"

typedef struct {
    ui_widget *w;           // the field's widget; NULL: none (no box, hidden type, or no memory)
    int group;              // radios: index in ui_view_forms.groups; else -1
} ui_view_fw;

// Radios of one name in one form share a parent widget: the toolkit makes the
// radios of a parent one exclusive group. The pane sits at the bounding box of
// its radios, below the other fields, and passes the mouse on like the pane.
typedef struct {
    ui_widget *pane;
    int form;
    const char *name;       // into the document
    int x, y, w, h;         // page pixels, set by ui__forms_place
} ui_view_group;

typedef struct {
    ui_widget *owner;       // the Markdown view (gets UI_FORM)
    ui_widget *pane;        // child of owner, at the view's rectangle
    const ui_view_model *doc;   // owner's, replaced in place
    const ui_view_layout *lay;
    const int *scroll;      // owner's scroll position, px
    ui_view_fw *f; int nf;    // per doc field
    int *box;               // per doc field: index in lay->fboxes, -1 none (made by place)
    ui_view_group *groups; int ngroups;
} ui_view_forms;

// Creates the pane (owner's child). 0, or -1 and errno.
int ui__forms_init(ui_view_forms *F, ui_widget *owner, const ui_view_model *doc,
                   const ui_view_layout *lay, const int *scroll);
// Destroys the field widgets (before the document is replaced or freed).
void ui__forms_clear(ui_view_forms *F);
// Frees the arrays (the widgets go with the owner).
void ui__forms_free(ui_view_forms *F);
// One widget per field box of the current document and layout. 0 or ENOMEM
// (the fields that failed have no widget; the rest work).
int ui__forms_build(ui_view_forms *F);
// The pane's rectangle in the owner (the view), then place.
void ui__forms_view(ui_view_forms *F, int x, int y, int w, int h);
// Moves the widgets to their boxes for the current layout and scroll; those outside
// the view are hidden (a focused one stays, clipped by the pane).
void ui__forms_place(ui_view_forms *F);
void ui__forms_set_font(ui_view_forms *F, int font);
// The doc field whose widget has the keyboard focus, or -1.
int ui__forms_focused(const ui_view_forms *F);
// Focuses the field's widget (it must be placed: scroll to it first). false: no widget.
bool ui__forms_focus(ui_view_forms *F, int field);
