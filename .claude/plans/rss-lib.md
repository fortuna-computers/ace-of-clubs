# Plan: feed library `sdk/rss` on yxml (17.14a). Effort M.

Goal: parse RSS 0.9x/2.0, RSS 1.0 (RDF) and Atom 1.0 from a byte stream into one in-memory
document, tested on the host with fixture files. No program yet (17.14b). Decisions:
modules/apps/rss.md "RSS reader (17.14)"; this plan adds only what the code needs.

Read first: `sdk/gopher/` as the model of an SDK library with its recipe (`sdk/ace.mk:93-95`,
`sdk/ace-program.cmake:106-108`, `test/host.mk:345-348`); `doc/developer/gopher.md` as the
model of its page.

## Steps

1. **Vendor yxml** into `sdk/yxml/`: `yxml.c`, `yxml.h`, `COPYING`, and `README.ace` (upstream
   URL, commit, date, "unchanged"; how to update), from the repository linked at
   https://dev.yorhel.nl/yxml. Upstream ships `yxml.c.in`/a generated `yxml.c`: take the
   generated one. Build it with the SDK's warnings; if a warning fires, silence it per file in
   the recipe, never by editing the source.
2. **`sdk/rss/rss.h`** (the public header; comments as in `sdk/gopher/*.h`):

   ```c
   #define RSS_MAX_ITEMS 200
   #define RSS_MAX_TEXT  (64 * 1024)   // bytes of one item's html
   #define RSS_MAX_FIELD 4096          // bytes of any other string

   typedef enum { RSS_FMT_RSS, RSS_FMT_RDF, RSS_FMT_ATOM } rss_format;

   typedef struct {
       const char *key;        // guid / Atom id, else link, else title: the item's stable key ("" if none of them)
       const char *title;      // plain text (tags stripped from an Atom type="html" title)
       const char *link;       // RSS <link>, Atom <link rel="alternate"> (or no rel) href; "" when none
       const char *author;     // RSS author / dc:creator, Atom author/name; ""
       const char *date_raw;   // as written: pubDate, dc:date, Atom updated (published wins); ""
       time_t date;            // UTC; 0 when missing or unparsed
       const char *html;       // the body as HTML (see the Decisions entry for which element)
       const char *image;      // media:thumbnail, media:content (medium="image" or an image type), enclosure type="image/*"; "" when none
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
   int rss_feed(rss_parser *p, const void *buf, size_t n);  // 0; -1 ENOMEM. XML errors are not -1: they end the parse, rss_end reports them
   rss_doc *rss_end(rss_parser *p, char *err, size_t err_size);  // frees p (always)
   void rss_free(rss_doc *d);                               // NULL is fine
   ```

   `rss_end` returns NULL and errno: `EBADMSG` "not a feed (root <html>)" when the root
   element is not `rss`, `rdf:RDF` or `feed`, or nothing parsed at all (empty input, an error
   before the root); `ENOMEM`. Once the root is recognized it always returns a document: an
   XML error or end of input in the middle sets `error` and keeps the items closed before it
   (lenient, like a browser: a feed cut by a dropped connection still shows).
3. **`sdk/rss/rss.c`**: the parser state (yxml_t with a 512-byte stack, the element path, the
   current item and string builders) and the yxml event handling. Map by path, not by name
   alone (an item's `title` vs the channel's vs `image/title`). Details:
   - Strip a UTF-8 BOM. Sniff the prolog's `encoding="..."` in the first bytes (before giving
     them to yxml); for ISO-8859-1/Latin-1 and Windows-1252 (any case, usual aliases) convert
     each byte to UTF-8 before yxml (the 0x80-0x9F table of Windows-1252 as in
     `sdk/mail/mime.c`, copied: the RSS library must not link the mail one). Check in yxml's
     source what it does with a non-UTF-8 `encoding` in the declaration (it is believed to
     ignore it); if it refuses it, blank the declaration's value before feeding it. Unknown
     charset: pass through, `charset_known = false`.
   - Atom `content`/`summary`/`title` `type`: `text` (default) escaped into HTML (`& < >`,
     newlines kept as `<br>` only in `content`), `html` taken as is, `xhtml`: the children of
     the wrapping `div` written back as markup (start tags with attributes re-escaped, end
     tags, text escaped).
   - RDF: items are siblings of `channel` under `rdf:RDF`; the same fields otherwise.
   - Strings grow in a builder up to their cap; past it, the rest is dropped and `truncated`
     set. All strings of one document live in one arena (one `free` in `rss_free`), copied in
     at each item's end.
   - Whitespace: trim leading and trailing blanks of every field except `html`.
4. **`sdk/rss/rss_date.c`** (+ a private header `rss_internal.h`): `int rss__date(const char *s,
   time_t *out)` for RFC 822 (`Sat, 19 Dec 2026 14:05:00 +0000`, weekday optional, 2- or
   4-digit year, seconds optional, zones `GMT UT Z EST EDT CST CDT MST MDT PST PDT`, `+hhmm`,
   military letters as +0000) and RFC 3339 (`2026-12-19T14:05:00Z`, fractions, `+hh:mm`, a
   space for `T`). UTC from a days-from-civil formula (there is no `timegm` in the ABI,
   `sdk/symbols.txt`). 0 or -1.
5. **Recipe** `ACE_RSS` (rss.c, rss_date.c, yxml.c) in `sdk/ace.mk` and
   `sdk/ace-program.cmake`, `-I .../rss -I .../yxml` on the include lines (`sdk/ace.mk:40`,
   `sdk/ace-program.cmake:54`), the headers in the SDK's installed-header list
   (`sdk/ace.mk:150`).
6. **Docs:** `doc/developer/rss.md` (the API, the field mapping table RSS/RDF/Atom -> field,
   limits, errors, a short example that parses a file), linked from `doc/README.md` and the
   developer index next to gopher. **Module file:** fill the Code map of
   `.claude/modules/apps/rss.md`; add its row to `.claude/design.md`'s module index.

## Tests

Host test `sdk/rss/test/test_rss.c` (`test_rss` in `test/host.mk`), fixtures in
`sdk/rss/test/feeds/`, small hand-written files. Each fixture is fed whole, then again in
1-byte chunks and in 7-byte chunks (same result: the streaming path).

- RSS 2.0 with two items: every field; `content:encoded` wins over `description`;
  `dc:creator` as author; `guid` as key; an item without guid keys on its link, one without
  both on its title.
- Description as entity-escaped HTML and as CDATA: same `html`.
- RDF (RSS 1.0) with `dc:date`.
- Atom: `link rel="alternate"` over `rel="self"`; `published` over `updated`; `content`
  type text (escaped, `<br>`), html, xhtml (markup written back, attributes escaped);
  `summary` when no content; `author/name`.
- Images: `media:thumbnail`, `enclosure type="image/jpeg"`; an `audio/mpeg` enclosure gives
  no image.
- Charset: ISO-8859-1 prolog with `é` as 0xE9 -> UTF-8; Windows-1252 0x93/0x94 -> curly
  quotes; `encoding="KOI8-R"` -> bytes unchanged, `charset_known` false; UTF-8 BOM.
- Caps: 201 items -> 200 and `items_dropped`; a 70 KB description -> 64 KB cut on a UTF-8
  boundary (a 3-byte character straddling the cap), `truncated`.
- Errors: an HTML page -> NULL, EBADMSG, err names `html`; empty input -> EBADMSG; a feed cut
  in the middle of the third item -> 2 items and `error` set; an undefined entity
  (`&nbsp;` in raw XML) -> the items before it and `error` naming the line.
- Dates (table-driven, `rss__date`): every zone form above, no weekday, 2-digit year, no
  seconds, fractions, `+05:30`, a leap day, garbage -> -1, an RSS date with a bad month ->
  item `date` 0 and `date_raw` kept.
- Path mapping: the channel's `title` and `image/title` don't leak into items.

No board test in this task (no program yet); `make` must still build with the recipe unused.

## Open

- An undefined entity ends the parse (yxml refuses it); feeds that write `&nbsp;` in raw XML
  lose everything after it. Provisional: keep that, the `error` says where. If it shows up in
  real feeds, a pre-pass mapping the common HTML entity names to numeric ones is the fix
  (OPEN_QUESTIONS "RSS reader (17.14)").
