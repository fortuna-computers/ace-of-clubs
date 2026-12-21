# Gopher library (`sdk/gopher/`)

The Gopher protocol as an SDK library: URLs (RFC 4266), parsing menus and texts, the item types, a history of pages, and a blocking fetch. The text-mode client [`gopher`](../user/apps/shell/gopher.md) is built on it. Its sources are compiled into each program that uses them (a static part of your program, not the kernel's ABI, no stability promise beyond the SDK's).

## Using it

Add `ACE_GOPHER` to the program's sources: `SOURCES ${ACE_GOPHER}` in CMake, `$(ACE_GOPHER)` as a prerequisite in make, as for [HTTP](http.md). It holds `gopher_url.c`, `gopher_menu.c`, `gopher_hist.c`, `gopher_net.c` and the [network helpers](util.md) the fetch needs to connect. The header path (`-I sdk/gopher`) is already in the SDK's flags.

```c
#include <gopher_url.h>
#include <gopher_menu.h>
#include <gopher_hist.h>
#include <gopher_net.h>
```

## `<gopher_url.h>`

```c
typedef struct {
    char host[GOPHER_HOST_MAX + 1];
    int port;                           // 1..65535
    char type;                          // item type; '1' for no path
    char selector[GOPHER_SEL_MAX + 1];
    int has_query;                      // a search query follows the selector
    char query[GOPHER_QUERY_MAX + 1];
} gopher_url_t;

int gopher_url_parse(const char *text, gopher_url_t *u, const char **err);
size_t gopher_url_format(const gopher_url_t *u, char *buf, size_t size);
```

- Limits: `GOPHER_HOST_MAX` 255, `GOPHER_SEL_MAX` 1023, `GOPHER_QUERY_MAX` 255 characters; `GOPHER_URL_MAX` is the size that holds any formatted URL.
- `gopher_url_parse` accepts `gopher://host[:port]/[T[selector]]`, also without the scheme. It returns 0, or -1 with `*err` set to a short reason: `"not a gopher URL"`, `"bad port"`, `"no host"` or `"too long"`.
- `gopher_url_format` writes the full `gopher://` form with special characters (controls, space, `%`, `<`, `>`) percent-encoded and returns the length, truncated to `size - 1` like `snprintf`.

## `<gopher_menu.h>`

```c
gopher_page_t *gopher_page_parse(gopher_parse_t how, const char *raw, size_t len, int truncated);
void gopher_page_free(gopher_page_t *p);
size_t gopher_page_bytes(const gopher_page_t *p);
```

- `how` is `GOPHER_PARSE_MENU` (type, display, selector, host, port per line), `GOPHER_PARSE_TEXT` (text for the screen, tabs expanded to 8 columns, counted in characters) or `GOPHER_PARSE_PLAIN` (text for stdout, tabs kept). `raw` is not kept. Returns NULL when out of memory. `truncated` records that the server's answer was cut at the cap (`p->truncated`).
- A page is `lines[0..n)`; each `gopher_line_t` has the item `type` (`'i'` for text lines and sloppy menu lines) and the offsets of its strings in `p->buf`. `gopher_text(p, i)` is the display text of line `i`.
- `gopher_page_bytes` is the memory the page holds (the history's cap uses it).

```c
gopher_action_t gopher_type_action(char type);
void gopher_type_label(char type, char *out);
int gopher_selectable(const gopher_page_t *p, int i);
void gopher_line_url(const gopher_page_t *p, int i, gopher_url_t *u);
void gopher_menu_line(const gopher_page_t *p, int i, char *buf, size_t size);
```

- `gopher_type_action` says what to do with an item type: `GOPHER_ACT_NONE` (shown only: info, error), `_MENU`, `_TEXT`, `_SEARCH`, `_BINARY` (saved to a file), `_WWW` (only the URL is shown), `_TELNET`, `_CSO` (unsupported) or `_UNKNOWN`.
- `gopher_type_label` writes the label (`"[DIR]"`; `"[ x ]"` for an unknown type `x`) into `out`, at least 8 bytes.
- `gopher_selectable`: can the cursor stop on line `i`, and open it. `gopher_line_url` is the URL line `i` points to.
- `gopher_menu_line` formats line `i` as the batch mode prints it: `LABEL DISPLAY`, and for a selectable item a tab and its URL. No line end.

## `<gopher_hist.h>`

The pages one can go back to.

```c
void gopher_hist_init(gopher_hist_t *h, size_t cap);
void gopher_hist_push(gopher_hist_t *h, const gopher_url_t *url, int sel, gopher_pos_t pos, gopher_page_t *page);
int gopher_hist_pop(gopher_hist_t *h, gopher_entry_t *out);
void gopher_hist_clear(gopher_hist_t *h);
```

- `gopher_hist_push` keeps a page being left (with the selected line `sel`, -1 for none, and the scroll position); the history owns `page` from then on (it may be NULL). At `GOPHER_HIST_MAX` (32) entries the oldest goes. While the pages total more than `cap` bytes, the oldest pages lose their content (`page` becomes NULL: fetch the URL again). `GOPHER_HIST_MEM` (2 MB) is the cap the terminal client uses.
- `gopher_hist_pop` gives the latest entry, and the caller owns its page; it returns -1 when the history is empty.
- `gopher_hist_clear` frees every page.

## `<gopher_net.h>`

```c
int gopher_fetch(const gopher_url_t *u, int cancel_fd, gopher_sink_t sink, void *ctx, char *err, size_t err_size);
int gopher_mem_sink(void *ctx, const char *data, size_t n);
```

- `gopher_fetch` looks up the host, connects, sends the request (selector, and a tab and the query for a search) and passes each piece of the answer to `sink(ctx, data, n)`. The sink returns 0 to go on, 1 to stop reading and count it a success, -1 for an error (`errno` set).
- With `cancel_fd >= 0`, a byte that arrives there (the keyboard, a pipe) cancels: it is read and dropped, along with whatever else is waiting. Pass -1 for none.
- Returns 0 when done, 1 when cancelled, -1 on failure, with a message (`"HOST: reason"`) in `err`.
- `gopher_mem_sink` is a sink that keeps the answer in a `gopher_mem_t` (`p`, `len`, `cap`; `truncated` is set when the answer reaches `GOPHER_ITEM_MAX`, 1 MB, and the rest is dropped). Set `progress(progress_ctx, total)` to be called after each piece. Zero the struct before the first call and `free(p)` at the end.
