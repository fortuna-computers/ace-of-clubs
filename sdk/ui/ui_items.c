// The rows of a list box (ui_internal.h): a growable array of text (owned
// copies), a program value and a selected flag. Pure: no widget, no backend.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int ui__items_insert(ui_items *it, int index, const char *text, intptr_t data)
{
    if (text == NULL || !ui__utf8_valid(text) || index < 0 || index > it->n)
        return EINVAL;
    if (it->n == it->cap) {
        int cap = it->cap != 0 ? it->cap * 2 : 8;
        ui_item *v = realloc(it->v, (size_t)cap * sizeof *v);
        if (v == NULL)
            return ENOMEM;
        it->v = v;
        it->cap = cap;
    }
    char *copy = strdup(text);
    if (copy == NULL)
        return ENOMEM;
    memmove(&it->v[index + 1], &it->v[index], (size_t)(it->n - index) * sizeof *it->v);
    it->v[index] = (ui_item){ .text = copy, .data = data, .icon = -1 };
    it->n++;
    return 0;
}

int ui__items_remove(ui_items *it, int index)
{
    if (index < 0 || index >= it->n)
        return EINVAL;
    free(it->v[index].text);
    memmove(&it->v[index], &it->v[index + 1], (size_t)(it->n - index - 1) * sizeof *it->v);
    it->n--;
    return 0;
}

int ui__items_set_text(ui_items *it, int index, const char *text)
{
    if (text == NULL || !ui__utf8_valid(text) || index < 0 || index >= it->n)
        return EINVAL;
    char *copy = strdup(text);
    if (copy == NULL)
        return ENOMEM;
    free(it->v[index].text);
    it->v[index].text = copy;
    return 0;
}

void ui__items_clear(ui_items *it)
{
    for (int i = 0; i < it->n; i++)
        free(it->v[i].text);
    free(it->v);
    *it = (ui_items){ 0 };
}
