// rss: feed parser (RSS 0.9x/2.0, RSS 1.0 / RDF and Atom 1.0) on the yxml XML parser.
// Parsing only: the caller fetches the bytes (sdk/http) and gives them in chunks.
// Behavior and the field mapping: doc/developer/lib-rss.md.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#define RSS_MAX_ITEMS 200
#define RSS_MAX_TEXT  (64 * 1024)   // bytes of one item's html
#define RSS_MAX_FIELD 4096          // bytes of any other string

typedef enum { RSS_FMT_RSS, RSS_FMT_RDF, RSS_FMT_ATOM } rss_format;

typedef struct {
    const char *key;        // guid / Atom id, else link, else title: the item's stable key ("" if none of them)
    const char *title;      // plain text (tags stripped from an Atom type="html" title)
    const char *link;       // RSS <link>, Atom <link rel="alternate"> (or no rel) href; "" when none
    const char *author;     // RSS author / dc:creator, Atom author/name; ""
    const char *date_raw;   // as written: Atom published (else updated), RSS pubDate / dc:date; ""
    time_t date;            // UTC; 0 when missing or unparsed
    const char *html;       // the body as HTML: content:encoded / Atom content, else description / summary; ""
    const char *image;      // media:thumbnail, media:content (an image), enclosure of type image/*; "" when none
    bool truncated;         // a string was cut at RSS_MAX_TEXT / RSS_MAX_FIELD
} rss_item;

typedef struct {
    rss_format format;
    const char *title, *link, *description;   // feed level; "" when absent
    const char *charset;    // as declared in the prolog; "UTF-8" when none
    bool charset_known;     // false: the bytes went through unconverted
    const char *error;      // "" or why parsing stopped early ("line 12: ..."): the items before it are kept
    bool items_dropped;     // the feed had more than RSS_MAX_ITEMS
    int nitems;
    rss_item *items;
} rss_doc;

typedef struct rss_parser rss_parser;

rss_parser *rss_new(void);                               // NULL, ENOMEM
// Give the next bytes of the feed. 0; -1 ENOMEM. XML errors are not -1: they end the
// parse (later bytes are ignored) and rss_end reports them.
int rss_feed(rss_parser *p, const void *buf, size_t n);
// Finish and return the document (free it with rss_free); frees p, always. NULL with errno
// EBADMSG when the input is not a feed (err says why, e.g. "not a feed (root <html>)"), or
// ENOMEM. Once the root element is recognized a document always comes back: an XML error or
// a cut feed sets doc->error and keeps the items closed before it. err (may be NULL) gets
// the message on failure, "" on success.
rss_doc *rss_end(rss_parser *p, char *err, size_t err_size);
void rss_free(rss_doc *d);                               // NULL is fine

// ---- OPML (feed lists) ----

typedef struct { char *url; char *title; } rss_outline;
// Every <outline> with an xmlUrl, at any depth (folders flattened), in document order;
// title = the title attribute, else text, else "". *out is malloc'd (free it with
// rss_opml_free; NULL when *n is 0). 0, or -1 and errno: EBADMSG (not OPML: the root is not
// <opml>, or an XML error; err says which, with the line), ENOMEM. Duplicate URLs are kept.
int rss_opml_parse(const char *text, size_t len, rss_outline **out, int *n,
                   char *err, size_t err_size);
void rss_opml_free(rss_outline *o, int n);
// OPML 2.0 text: <head><title>title</title></head> and one <outline type="rss" text= title=
// xmlUrl=> per entry (an empty title is written as the URL), values escaped. malloc'd,
// *len set; NULL and ENOMEM.
char *rss_opml_write(const rss_outline *o, int n, const char *title, size_t *len);
