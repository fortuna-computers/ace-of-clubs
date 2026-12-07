// gopher: a Gopher (RFC 1436) client (task 8.10).
// Usage: gopher [URL]      full-screen browser
//        gopher -p URL     print one item on stdout (for scripts and tests)
// The start page is the URL, else the setting gopher.home.
#include <ace/config.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gopher_menu.h"
#include "gopher_net.h"
#include "gopher_ui.h"
#include "gopher_url.h"

#define USAGE "usage: gopher [-p] [url]\n"

static int write_failed(void)
{
    fprintf(stderr, "gopher: write: %s\n", strerror(errno));
    return 1;
}

static int stdout_sink(void *ctx, const char *data, size_t n)
{
    (void)ctx;
    return fwrite(data, 1, n, stdout) == n ? 0 : -1;
}

// -p: one item to stdout.
static int print_item(const gopher_url_t *u)
{
    gopher_action_t a = gopher_type_action(u->type);
    if (a == GOPHER_ACT_SEARCH && !u->has_query) {
        fprintf(stderr, "gopher: URL: search needs a query\n");
        return 1;
    }
    char err[200];
    int menu = a == GOPHER_ACT_MENU || a == GOPHER_ACT_SEARCH;
    int text = a == GOPHER_ACT_TEXT || a == GOPHER_ACT_NONE;
    if (!menu && !text) {   // anything else goes through as it came
        int r = gopher_fetch(u, -1, stdout_sink, NULL, err, sizeof err);
        if (r < 0)
            return fprintf(stderr, "gopher: %s\n", err), 1;
        return fflush(stdout) == 0 ? 0 : write_failed();
    }
    gopher_mem_t mem = { 0 };
    int r = gopher_fetch(u, -1, gopher_mem_sink, &mem, err, sizeof err);
    if (r < 0) {
        free(mem.p);
        return fprintf(stderr, "gopher: %s\n", err), 1;
    }
    gopher_page_t *p = gopher_page_parse(menu ? GOPHER_PARSE_MENU : GOPHER_PARSE_PLAIN, mem.p, mem.len, mem.truncated);
    free(mem.p);
    if (p == NULL) {
        fprintf(stderr, "gopher: out of memory\n");
        return 1;
    }
    for (int i = 0; i < p->n; i++) {
        if (menu) {
            char line[GOPHER_URL_MAX + 600];
            gopher_menu_line(p, i, line, sizeof line);
            puts(line);
        } else {
            puts(gopher_text(p, i));
        }
    }
    if (p->truncated)
        fprintf(stderr, "gopher: truncated at 1 MB\n");
    gopher_page_free(p);
    return fflush(stdout) == 0 ? 0 : write_failed();
}

int main(int argc, char **argv)
{
    int batch = argc > 1 && strcmp(argv[1], "-p") == 0;
    int first = batch ? 2 : 1;
    if (argc - first > 1 || (batch && argc - first != 1) || (argc > first && argv[first][0] == '-')) {
        fputs(USAGE, stderr);
        return 2;
    }
    char text[ACE_CONFIG_VALUE_MAX + 1];
    if (argc > first)
        snprintf(text, sizeof text, "%s", argv[first]);
    else
        ace_config_get("gopher", "home", "gopher://gopher.floodgap.com/", text, sizeof text);
    gopher_url_t u;
    const char *why;
    if (gopher_url_parse(text, &u, &why) != 0) {
        fprintf(stderr, "gopher: %s: %s\n", text, why);
        return 2;
    }
    return batch ? print_item(&u) : gopher_browse(&u);
}
