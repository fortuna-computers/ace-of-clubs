// Host tests for the Gemini history stacks (programs/wm/gemini/gemini_hist.c, task 17.19c1).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gemini_hist.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static char *page(size_t n)
{
    char *p = malloc(n + 1);
    memset(p, 'x', n);
    p[n] = '\0';
    return p;
}

static void test_push_pop(void)
{
    gemini_hist_t h;
    gemini_hist_init(&h, 1024);
    gemini_entry_t e;
    CHECK(gemini_hist_pop(&h, &e) == -1);
    gemini_hist_push(&h, "gemini://a/", 3, page(10), 10, NULL);
    gemini_hist_push(&h, "gemini://b/", 7, NULL, 0, NULL);
    CHECK(h.n == 2);
    CHECK(gemini_hist_pop(&h, &e) == 0 && strcmp(e.url, "gemini://b/") == 0 && e.scroll == 7 && e.md == NULL);
    CHECK(gemini_hist_pop(&h, &e) == 0 && strcmp(e.url, "gemini://a/") == 0 && e.scroll == 3 && e.md_len == 10);
    free(e.md);
    CHECK(gemini_hist_pop(&h, &e) == -1);
}

static void test_info_travels(void)
{
    gemini_hist_t h;
    gemini_hist_init(&h, 1024);
    gemini_pageinfo_t in = { .status = 20, .trust = GI_CHANGED_ACCEPTED };
    snprintf(in.meta, sizeof in.meta, "text/gemini");
    gemini_hist_push(&h, "gemini://a/", 0, NULL, 0, &in);
    gemini_hist_push(&h, "gemini://b/", 0, NULL, 0, NULL);
    gemini_entry_t e;
    CHECK(gemini_hist_pop(&h, &e) == 0 && e.info.status == 0);
    CHECK(gemini_hist_pop(&h, &e) == 0 && e.info.status == 20 && e.info.trust == GI_CHANGED_ACCEPTED
          && strcmp(e.info.meta, "text/gemini") == 0);
}

static void test_cap_of_entries(void)
{
    gemini_hist_t h;
    gemini_hist_init(&h, 1 << 20);
    for (int i = 0; i < GEMINI_HIST_MAX + 5; i++) {
        char url[40];
        snprintf(url, sizeof url, "gemini://h/%d", i);
        gemini_hist_push(&h, url, i, page(4), 4, NULL);
    }
    CHECK(h.n == GEMINI_HIST_MAX);
    gemini_entry_t e;
    CHECK(gemini_hist_pop(&h, &e) == 0 && strcmp(e.url, "gemini://h/54") == 0);
    free(e.md);
    CHECK(strcmp(h.e[0].url, "gemini://h/5") == 0);   // the five oldest went
    gemini_hist_clear(&h);
    CHECK(h.n == 0);
}

static void test_cap_of_bytes(void)
{
    gemini_hist_t h;
    gemini_hist_init(&h, 100);
    gemini_hist_push(&h, "gemini://a/", 0, page(60), 60, NULL);
    gemini_hist_push(&h, "gemini://b/", 0, page(60), 60, NULL);   // 120 > 100: the oldest page is dropped
    CHECK(h.n == 2 && h.e[0].md == NULL && h.e[0].md_len == 0 && h.e[1].md != NULL);
    CHECK(strcmp(h.e[0].url, "gemini://a/") == 0);          // its URL stays: fetch it again
    gemini_hist_clear(&h);
}

int main(void)
{
    test_push_pop();
    test_info_travels();
    test_cap_of_entries();
    test_cap_of_bytes();
    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    else
        puts("test_gemini_hist: ok");
    return failures != 0;
}
