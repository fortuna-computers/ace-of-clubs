// The tree view's nodes and its visible rows (ui_internal.h, task 9.2.17a):
// nodes with a parent, ordered children, text, a program value and the
// expanded/expandable flags, plus the flattened list of rows the widget
// draws. Pure: no widget, no backend.
//
// Freeing and flattening recurse once per level; real trees here are less
// than 32 levels deep, so the stack is not a concern.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

void ui__tree_init(ui_tree_store *s)
{
    *s = (ui_tree_store){ 0 };
    s->root.owner = s;
    s->root.icon = -1;
    s->root.expanded = true;   // the top level always shows
    s->stale = true;
}

static void free_kids(ui_tree_node *n)
{
    for (int i = 0; i < n->nkids; i++) {
        ui_tree_node *k = n->kids[i];
        free_kids(k);
        free(k->kids);
        free(k->text);
        k->owner = NULL;
        free(k);
    }
    n->nkids = 0;
}

void ui__tree_free(ui_tree_store *s)
{
    free_kids(&s->root);
    free(s->root.kids);
    free(s->rows);
    free(s->depth);
    *s = (ui_tree_store){ 0 };
}

bool ui__tree_owned(const ui_tree_store *s, const ui_tree_node *n)
{
    return n != NULL && n->owner == s;
}

int ui__tree_insert(ui_tree_store *s, ui_tree_node *parent, int index, const char *text,
                    intptr_t data, ui_tree_node **out)
{
    if (parent == NULL)
        parent = &s->root;
    if (!ui__tree_owned(s, parent) || text == NULL || !ui__utf8_valid(text) || index < 0 ||
        index > parent->nkids)
        return EINVAL;
    if (parent->nkids == parent->cap) {
        int cap = parent->cap != 0 ? parent->cap * 2 : 4;
        ui_tree_node **kids = realloc(parent->kids, (size_t)cap * sizeof *kids);
        if (kids == NULL)
            return ENOMEM;
        parent->kids = kids;
        parent->cap = cap;
    }
    ui_tree_node *n = calloc(1, sizeof *n);
    char *copy = strdup(text);
    if (n == NULL || copy == NULL) {
        free(n);
        free(copy);
        return ENOMEM;
    }
    *n = (ui_tree_node){ .parent = parent, .text = copy, .data = data, .icon = -1, .owner = s };
    memmove(&parent->kids[index + 1], &parent->kids[index],
            (size_t)(parent->nkids - index) * sizeof *parent->kids);
    parent->kids[index] = n;
    parent->nkids++;
    if (ui__tree_visible(s, n))
        s->stale = true;
    if (out != NULL)
        *out = n;
    return 0;
}

int ui__tree_index(const ui_tree_node *n)
{
    const ui_tree_node *p = n->parent;
    for (int i = 0; i < p->nkids; i++)
        if (p->kids[i] == n)
            return i;
    return -1;   // not reached for a node in a store
}

int ui__tree_remove(ui_tree_store *s, ui_tree_node *n)
{
    if (!ui__tree_owned(s, n) || n == &s->root)
        return EINVAL;
    ui_tree_node *p = n->parent;
    int i = ui__tree_index(n);
    memmove(&p->kids[i], &p->kids[i + 1], (size_t)(p->nkids - i - 1) * sizeof *p->kids);
    p->nkids--;
    free_kids(n);
    free(n->kids);
    free(n->text);
    n->owner = NULL;
    free(n);
    s->removals++;
    s->stale = true;
    return 0;
}

int ui__tree_remove_children(ui_tree_store *s, ui_tree_node *n)
{
    if (n == NULL)
        n = &s->root;
    if (!ui__tree_owned(s, n))
        return EINVAL;
    if (n->nkids == 0)
        return 0;
    free_kids(n);
    s->removals++;
    s->stale = true;
    return 0;
}

int ui__tree_set_text(ui_tree_store *s, ui_tree_node *n, const char *text)
{
    if (!ui__tree_owned(s, n) || n == &s->root || text == NULL || !ui__utf8_valid(text))
        return EINVAL;
    char *copy = strdup(text);
    if (copy == NULL)
        return ENOMEM;
    free(n->text);
    n->text = copy;
    return 0;
}

bool ui__tree_visible(const ui_tree_store *s, const ui_tree_node *n)
{
    (void)s;
    for (const ui_tree_node *p = n->parent; p != NULL; p = p->parent)
        if (!p->expanded)
            return false;
    return true;
}

void ui__tree_set_expanded(ui_tree_store *s, ui_tree_node *n, bool on)
{
    if (n->expanded == on)
        return;
    n->expanded = on;
    if (n->nkids > 0 && ui__tree_visible(s, n))
        s->stale = true;
}

// The visible nodes below n (n's own row not counted).
static int count_rows(const ui_tree_node *n)
{
    int c = 0;
    if (n->expanded)
        for (int i = 0; i < n->nkids; i++)
            c += 1 + count_rows(n->kids[i]);
    return c;
}

static void fill_rows(ui_tree_store *s, ui_tree_node *n, int depth)
{
    if (!n->expanded)
        return;
    for (int i = 0; i < n->nkids; i++) {
        s->rows[s->nrows] = n->kids[i];
        s->depth[s->nrows] = depth;
        s->nrows++;
        fill_rows(s, n->kids[i], depth + 1);
    }
}

int ui__tree_rows(ui_tree_store *s)
{
    if (!s->stale)
        return s->nrows;
    int n = count_rows(&s->root);
    if (n > s->rows_cap) {
        ui_tree_node **rows = realloc(s->rows, (size_t)n * sizeof *rows);
        if (rows == NULL)
            return -1;
        s->rows = rows;
        int *depth = realloc(s->depth, (size_t)n * sizeof *depth);
        if (depth == NULL)
            return -1;
        s->depth = depth;
        s->rows_cap = n;
    }
    s->nrows = 0;
    fill_rows(s, &s->root, 0);
    s->stale = false;
    return s->nrows;
}

int ui__tree_row_of(ui_tree_store *s, const ui_tree_node *n)
{
    if (ui__tree_rows(s) < 0)
        return -1;
    for (int i = 0; i < s->nrows; i++)
        if (s->rows[i] == n)
            return i;
    return -1;
}

ui_tree_node *ui__tree_after_remove(const ui_tree_node *n)
{
    const ui_tree_node *p = n->parent;
    int i = ui__tree_index(n);
    if (i + 1 < p->nkids)
        return p->kids[i + 1];
    if (i > 0)
        return p->kids[i - 1];
    return p->parent != NULL ? (ui_tree_node *)p : NULL;   // the hidden root is no node
}

bool ui__tree_has_box(const ui_tree_node *n)
{
    return n->nkids > 0 || n->expandable;
}

bool ui__tree_contains(const ui_tree_node *a, const ui_tree_node *n)
{
    for (; n != NULL; n = n->parent)
        if (n == a)
            return true;
    return false;
}
