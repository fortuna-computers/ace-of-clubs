// wiki_options.c: see wiki_options.h.
#include "wiki_options.h"

#include <ace/config.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

void wiki_options_load(wiki_options *o)
{
    char v[16];
    ace_config_get("wiki", "lang", "en", v, sizeof v);
    snprintf(o->lang, sizeof o->lang, "%s", strcmp(v, "pt") == 0 ? "pt" : "en");
    ace_config_get("wiki", "load", "whole", v, sizeof v);
    o->sections = strcmp(v, "sections") == 0;
    ace_config_get("wiki", "images", "1", v, sizeof v);
    o->images = strcmp(v, "0") != 0;
}

static struct {
    ui_window *dlg;
    ui_widget *lang[2], *load[2], *images;
    wiki_options *o;
} d;

static void on_ok(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    wiki_options next = *d.o;
    snprintf(next.lang, sizeof next.lang, "%s", ui_radio_get(d.lang[1]) ? "pt" : "en");
    next.sections = ui_radio_get(d.load[1]);
    next.images = ui_check_get(d.images);
    if (ace_config_set("wiki", "lang", next.lang) != 0
        || ace_config_set("wiki", "load", next.sections ? "sections" : "whole") != 0
        || ace_config_set("wiki", "images", next.images ? "1" : "0") != 0) {
        char msg[96];
        snprintf(msg, sizeof msg, "Can't save the options: %s", strerror(errno));
        ui_message_box_run(d.dlg, "Wikipedia", msg, UI_MB_OK | UI_MB_ERROR);
        return;
    }
    *d.o = next;
    ui_dialog_end(d.dlg, UI_ID_OK);
}

static void on_cancel(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_dialog_end(d.dlg, UI_ID_CANCEL);
}

bool wiki_options_dialog(ui_window *owner, wiki_options *o)
{
    memset(&d, 0, sizeof d);
    d.o = o;
    d.dlg = ui_dialog_new(owner, "Wikipedia Options", 300, 218, 0);
    if (d.dlg == NULL)
        return false;
    ui_widget *g1 = ui_group_new(d.dlg, 8, 4, 284, 56, "Language at start");
    ui_widget *g2 = ui_group_new(d.dlg, 8, 64, 284, 80, "Load articles");
    if (g1 == NULL || g2 == NULL)
        goto fail;
    d.lang[0] = ui_radio_new(g1, 12, 8, 0, 20, "English");
    d.lang[1] = ui_radio_new(g1, 130, 8, 0, 20, "Portuguese");
    d.load[0] = ui_radio_new(g2, 12, 8, 0, 20, "Whole article");
    d.load[1] = ui_radio_new(g2, 12, 32, 0, 20, "Section by section (not yet)");
    d.images = ui_check_new(d.dlg, 16, 152, 0, 20, "Show pictures (not yet)");
    ui_widget *ok = ui_button_new(d.dlg, 124, 184, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, 212, 184, 80, 26, "Cancel");
    if (d.lang[1] == NULL || d.load[1] == NULL || d.images == NULL || ok == NULL || cancel == NULL)
        goto fail;
    ui_radio_set(d.lang[strcmp(o->lang, "pt") == 0 ? 1 : 0]);
    ui_radio_set(d.load[o->sections ? 1 : 0]);
    ui_check_set(d.images, o->images);
    ui_widget_enable(d.load[1], false);   // 17.15f
    ui_widget_enable(d.images, false);    // 17.15e
    ui_on(ok, UI_CLICKED, on_ok, NULL);
    ui_on(cancel, UI_CLICKED, on_cancel, NULL);
    ui_window_set_default(d.dlg, ok);
    ui_window_set_cancel(d.dlg, cancel);
    return ui_dialog_run(d.dlg) == UI_ID_OK;
fail:
    ui_widget_destroy(d.dlg);
    return false;
}
