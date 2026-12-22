// web_util: the pure parts of the web browser (task 14.3h): history, address and link
// resolution, Content-Type, and the small HTML pages the browser makes itself. No UI and no
// I/O, so the host tests cover them (test/test_web.c).
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define WEB_HIST_MAX 50
#define WEB_URL_MAX  1600      // a formatted URL: host, port and target

typedef struct {
    char *url;                  // malloc'd
    int id;                     // unique in this history (never reused), for web_pages
    int scroll;                 // pixels, as ui_view_scroll
} web_hist_entry;

typedef struct {
    web_hist_entry e[WEB_HIST_MAX];
    int n;                      // entries
    int cur;                    // the shown one; -1 when empty
    int next_id;                // the id of the next entry
} web_hist;

void web_hist_init(web_hist *h);
void web_hist_free(web_hist *h);
// A new page after the current one: forward entries are dropped, the oldest goes when full.
// 0, or -1 and errno ENOMEM.
int web_hist_visit(web_hist *h, const char *url);
// Remember the current page's scroll position (no entry: nothing).
void web_hist_set_scroll(web_hist *h, int y);
// The ids of the entries held, oldest first (room for WEB_HIST_MAX); returns how many.
int web_hist_ids(const web_hist *h, int *ids);
const web_hist_entry *web_hist_current(const web_hist *h);
bool web_hist_can_back(const web_hist *h);
bool web_hist_can_forward(const web_hist *h);
// Move and return the entry now current, or NULL when there is none that way.
const web_hist_entry *web_hist_back(web_hist *h);
const web_hist_entry *web_hist_forward(web_hist *h);

// What the user typed in the address field -> a URL. "about:blank" and http(s) URLs stay,
// text with no scheme gets "https://". 0, or -1 and errno: EINVAL (empty), ENAMETOOLONG,
// EPROTONOSUPPORT (another scheme).
int web_address(const char *text, char *out, size_t size);

// What the user typed in the address field -> a URL, for a browser: as web_address, except
// that text with a space, or with no dot (and not "host:port"), is a search: search is a
// template where "%s" becomes the words, urlencoded ("a b" -> "a+b"). With no "%s" the words
// are appended. Same errors; EINVAL also for an empty search template.
int web_input(const char *text, const char *search, char *out, size_t size);

// A link target against the page's URL (base "" or "about:blank": no page, the target must
// be absolute). out is the URL without its fragment, frag the fragment ("" when none).
// 0, or -1 and errno: EINVAL (a bad URL), ENAMETOOLONG, EPROTONOSUPPORT (mailto:, ftp:...).
int web_resolve(const char *base, const char *target, char *out, size_t size,
                char *frag, size_t frag_size);

// The request a submitted form makes. page: the page's URL; action, method ("GET" or "POST",
// any case), data: from ui_view_submit. GET: the action's query is replaced by data. POST: url
// is the action and body the data. Same errors as web_resolve.
typedef struct {
    char url[WEB_URL_MAX];
    bool post;
    const char *body;           // POST: data (not copied); GET: NULL
    size_t body_len;
} web_form_req;
int web_form_request(const char *page, const char *action, const char *method,
                     const char *data, size_t data_len, web_form_req *out);

// The file name to offer for a download of url: its last path segment, "download" if none.
void web_download_name(const char *url, char *out, size_t size);

// Splits "text/html; charset=UTF-8" into a lower-case type and charset ("" when absent).
void web_content_type(const char *ct, char *type, size_t type_size, char *charset, size_t cs_size);

typedef enum { WEB_HTML, WEB_TEXT, WEB_MARKDOWN, WEB_IMAGE, WEB_OTHER } web_kind;
// What to do with a body: by its type; with no type, HTML if it starts with '<'.
web_kind web_kind_of(const char *type, const char *body, size_t len);
// Servers often send pictures with no type or as application/octet-stream: then, when the URL's
// path ends in an extension of a picture web shows, type becomes that picture's "image/..." type.
void web_guess_type(char *type, size_t type_size, const char *url);
// The page that shows the picture at url (NULL and errno ENOMEM).
char *web_image_html(const char *url);

// malloc'd HTML pages (NULL and errno ENOMEM on failure): text shown as a <pre>, and the
// page for a load that failed (the URL and what went wrong).
char *web_plain_html(const char *text, size_t len);
char *web_error_html(const char *url, const char *msg);
// A notice page with a heading and one line.
char *web_notice_html(const char *title, const char *line);
