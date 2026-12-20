// wiki_options: Wiki > Options, the settings in [wiki] of the card's config (ace_config_*):
// lang (the language at start), load (whole article or section by section) and images.
#pragma once
#include <stdbool.h>

#include "ui.h"
#include "wiki_api.h"

typedef struct {
    char lang[WIKI_LANG_MAX];   // "en" or "pt"
    bool sections;              // load = sections (17.15f); false: whole
    bool images;                // show the article's pictures (17.15e)
} wiki_options;

// Read the settings (defaults: en, whole, images on).
void wiki_options_load(wiki_options *o);
// A modal dialog over owner on a copy of *o. OK writes the settings and updates *o: true.
bool wiki_options_dialog(ui_window *owner, wiki_options *o);
