// gemini: the pages one can go back to, pure.
#pragma once
#include <stddef.h>

#include "gemini_info.h"

#define GEMINI_URL_MAX 1100
#define GEMINI_HIST_MAX 50                  // entries in each stack
#define GEMINI_HIST_MEM (2 * 1024 * 1024)   // bytes of Markdown kept in each

typedef struct {
    char url[GEMINI_URL_MAX];
    int scroll;
    char *md;           // the page as Markdown; NULL once dropped for memory: fetch again
    size_t md_len;
    gemini_pageinfo_t info;   // the fetch behind the page, for Page > Info
} gemini_entry_t;

typedef struct {
    gemini_entry_t e[GEMINI_HIST_MAX];  // oldest first
    int n;
    size_t cap;
} gemini_hist_t;

void gemini_hist_init(gemini_hist_t *h, size_t cap);
// Keep a page one leaves (the history owns md from now on; may be NULL; info is copied, NULL: none). The oldest entry goes
// when there are GEMINI_HIST_MAX, and the oldest pages lose their Markdown while the total is
// over the cap.
void gemini_hist_push(gemini_hist_t *h, const char *url, int scroll, char *md, size_t md_len,
                      const gemini_pageinfo_t *info);
// The latest entry (the caller owns its md); -1 when empty.
int gemini_hist_pop(gemini_hist_t *h, gemini_entry_t *out);
void gemini_hist_clear(gemini_hist_t *h);
