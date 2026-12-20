# Feed library (`sdk/rss/`)

A parser for RSS 0.91/0.92/2.0, RSS 1.0 (RDF) and Atom 1.0 feeds, on the vendored XML parser yxml (`sdk/yxml/`). It parses only: the caller fetches the bytes (with the [HTTP library](http.md)) and gives them in chunks, and gets one in-memory document. Its sources are compiled into each program that uses them (a static part of your program, not the kernel's ABI, no stability promise beyond the SDK's).

## Using it

Add `ACE_RSS` to the program's sources: `SOURCES ${ACE_RSS}` in CMake, `$(ACE_RSS)` as a prerequisite in make, as for [HTTP](http.md). It holds `rss.c`, `rss_date.c` and `yxml_ace.c` (yxml itself, unchanged). The header paths are already in the SDK's flags.

```c
#include <rss.h>
```

## `<rss.h>`

```c
rss_parser *rss_new(void);
int rss_feed(rss_parser *p, const void *buf, size_t n);
rss_doc *rss_end(rss_parser *p, char *err, size_t err_size);
void rss_free(rss_doc *d);
```

- `rss_new` returns a parser, or NULL (`ENOMEM`). It needs about 3 KB, plus the strings of the item being read.
- `rss_feed` takes the next bytes of the feed, in chunks of any size (one byte is fine). It returns 0, or -1 with `ENOMEM`. An XML error is not an error here: it ends the parse (later bytes are ignored) and `rss_end` reports it.
- `rss_end` finishes the parse, frees the parser (always) and returns the document. It returns NULL when there is none: `errno` is `EBADMSG` when the input is not a feed (empty, no root element, or a root other than `rss`, `rdf:RDF` and `feed`), or `ENOMEM`. `err` (may be NULL) gets the reason, for example `not a feed (root <html>)` or `not a feed (empty)`; on success it is set to `""`.
- Once the root element is recognized a document always comes back: an XML error or a feed that ends in the middle sets `doc->error` (`"line 12: unexpected end of file"`) and keeps the items closed before it. A feed cut by a dropped connection still shows what arrived.
- `rss_free` releases a document. NULL is fine.

```c
typedef struct {
    rss_format format;      // RSS_FMT_RSS, RSS_FMT_RDF, RSS_FMT_ATOM
    const char *title, *link, *description;   // feed level; "" when absent
    const char *charset;    // as declared in the prolog; "UTF-8" when none
    bool charset_known;     // false: the bytes went through unconverted
    const char *error;      // "" or why parsing stopped early
    bool items_dropped;     // the feed had more than RSS_MAX_ITEMS
    int nitems;
    rss_item *items;        // in the feed's order
} rss_doc;
```

Every string is UTF-8, never NULL, and lives as long as the document (one block of memory, freed by `rss_free`).

```c
typedef struct {
    const char *key;        // the item's stable key: guid / Atom id, else link, else title ("" if none)
    const char *title;      // plain text
    const char *link;
    const char *author;
    const char *date_raw;   // as written in the feed
    time_t date;            // UTC; 0 when missing or not understood
    const char *html;       // the body as HTML
    const char *image;      // a picture URL
    bool truncated;         // a string was cut at RSS_MAX_TEXT / RSS_MAX_FIELD
} rss_item;
```

### What goes where

| Field | RSS 2.0 / 0.9x | RSS 1.0 (RDF) | Atom |
|---|---|---|---|
| `title` | `title` | `title` | `title` (an escaped-HTML `type="html"` title loses its tags) |
| `link` | `link` | `link` | `link` with `rel="alternate"` or no `rel` |
| `author` | `dc:creator`, else `author` | `dc:creator` | `author/name` |
| `date_raw` | `pubDate`, `dc:date` | `dc:date` | `published`, else `updated` |
| `html` | `content:encoded`, else `description` | the same | `content`, else `summary` |
| `image` | see below | see below | see below |
| `key` | `guid`, else `link`, else `title` | `link`, else `title` | `id`, else `link`, else `title` |

- The first of a repeated element wins (a second `link` is usually a mirror). Elements are matched by their place in the document, so the channel's `title` and `image/title` never become an item's.
- The feed's `title`, `link` and `description` (Atom: `subtitle`) are read the same way from the channel (or the `feed` element).
- Plain strings have their edge blanks removed and inner runs of blanks and line breaks collapsed to one space. `html` is kept as written.
- `image` is the first of: `media:thumbnail`, `media:content` (with `medium="image"`, an `image/*` type, or, with neither, an image file extension), an `enclosure` of an `image/*` type (Atom: a `link rel="enclosure"`). An audio or video enclosure gives none.
- Atom's `content` and `summary` by `type`: `text` (the default) is escaped into HTML (`&`, `<`, `>`; in `content` a newline becomes `<br>`), `html` is taken as is, `xhtml` has the children of its wrapping `div` written back as markup. RSS descriptions are HTML already, whether they came escaped or in CDATA; markup written unescaped in the XML is written back too.
- Names are matched as written, with the conventional prefixes (`content:`, `dc:`, `media:`, `atom:`) and Atom's default namespace. A feed that binds those namespaces to other prefixes loses those fields.

### Dates

`date_raw` is the text of the feed's date and `date` its value in UTC seconds. RFC 822 (`Sat, 19 Dec 2026 14:05:00 +0000`: the weekday and the seconds optional, a 2- or 4-digit year, the zones `GMT UT UTC Z EST EDT CST CDT MST MDT PST PDT`, `+hhmm`, a military letter as UTC) and RFC 3339 (`2026-12-19T14:05:00Z`, fractions, `+hh:mm`, a space for the `T`, or just a date) are understood. Anything else leaves `date` 0 and `date_raw` as it was.

### Limits

- `RSS_MAX_ITEMS` 200: later items are dropped and `items_dropped` is set.
- `RSS_MAX_TEXT` 64 KB for an item's `html`, `RSS_MAX_FIELD` 4096 bytes for any other string. A longer string is cut on a UTF-8 boundary and the item's `truncated` is set.
- Elements nest at most 48 deep (and yxml's 512-byte stack limits the names): a deeper feed ends with an `error`.

### Character sets

A UTF-8 byte order mark is skipped. The `encoding` of the XML declaration is read: ISO-8859-1 (and its usual names) and Windows-1252 are converted to UTF-8 while parsing, UTF-8 and US-ASCII pass. Any other charset passes through unconverted and `charset_known` is false.

### Entities

XML knows `&amp; &lt; &gt; &quot; &apos;` and numeric references. An HTML entity name written in raw XML (`&nbsp;`) is an XML error: the parse stops there, and the items before it are kept (with `error` naming the line).

## OPML

Feed lists, in `<rss.h>` and the same recipe `ACE_RSS` (`rss_opml.c`).

```c
typedef struct { char *url; char *title; } rss_outline;

int rss_opml_parse(const char *text, size_t len, rss_outline **out, int *n,
                   char *err, size_t err_size);
void rss_opml_free(rss_outline *o, int n);
char *rss_opml_write(const rss_outline *o, int n, const char *title, size_t *len);
```

`rss_opml_parse` returns every `<outline>` that has an `xmlUrl`, at any depth (folders are
flattened), in document order. `title` is the `title` attribute, else `text`, else `""`;
values are cut at 4095 bytes. Duplicate URLs are kept: the caller merges. `*out` is malloc'd
(free it with `rss_opml_free`) and NULL when `*n` is 0. It returns 0, or -1 with `errno`
`EBADMSG` (the root is not `<opml>`, or an XML error: `err` says `not OPML (root <rss>)` or
`line N: ...`) or `ENOMEM`. A UTF-8 byte order mark is skipped; the text is taken as UTF-8.
It stops at 5000 outlines.

`rss_opml_write` returns an OPML 2.0 document: `<head><title>title</title></head>` and one
`<outline type="rss" text= title= xmlUrl=>` per entry (an empty title is written as the URL).
`& < > "` and tab, newline and carriage return are escaped. malloc'd, `*len` set; NULL and
`ENOMEM` on failure.

## Example

```c
#include <rss.h>
#include <stdio.h>

// Print the titles of a feed read from a file.
int print_titles(FILE *f)
{
    rss_parser *p = rss_new();
    if (!p)
        return -1;
    char buf[512];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        if (rss_feed(p, buf, n) != 0)
            break;
    char err[128];
    rss_doc *d = rss_end(p, err, sizeof err);
    if (!d) {
        fprintf(stderr, "%s\n", err);
        return -1;
    }
    for (int i = 0; i < d->nitems; i++)
        printf("%s\n", d->items[i].title);
    if (*d->error)
        fprintf(stderr, "stopped early: %s\n", d->error);
    rss_free(d);
    return 0;
}

int main(int argc, char **argv)
{
    FILE *f = argc > 1 ? fopen(argv[1], "r") : stdin;
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    return print_titles(f) == 0 ? 0 : 1;
}
```
