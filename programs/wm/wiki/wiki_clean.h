// wiki_clean: trims the HTML the MediaWiki API gives for an article before the document view
// lays it out: edit links, references, navigation boxes, maintenance boxes and the sections
// that only list sources. A small tag scanner, not a parser. Pure: no I/O.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// The widest picture, in px, that wiki_clean picks from an img's srcset: the view's text width at
// the widest window. An img keeps only the one source it picks (src; its srcset is dropped).
#define WIKI_IMG_MAX_W 600

// html[len] must be NUL. A new NUL-terminated buffer with the cleaned copy of html (len bytes) for an article in lang
// ("en" or "pt": the language of the section names to drop), its length in *out_len (may be
// NULL). NULL on out of memory. Anything it cannot match with certainty (an element whose end
// is not found, a tag that never closes) is kept.
char *wiki_clean(const char *html, size_t len, const char *lang, size_t *out_len);

// True for a level-2 section's heading that wiki_clean drops with its contents (References, ...).
bool wiki_clean_drops_section(const char *heading, const char *lang);
