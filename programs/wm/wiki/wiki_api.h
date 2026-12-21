// wiki_api: the MediaWiki API's URLs and answers, and what a link in an article means.
// Pure: no I/O. Answers are read with cJSON (sdk/cjson) into structs the caller frees.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define WIKI_LANG_MAX 8
#define WIKI_TITLE_MAX 256
#define WIKI_URL_MAX 1024
#define WIKI_ERR_MAX 96

// The User-Agent every request sends (Wikimedia's policy asks API clients for a contact).
#define WIKI_USER_AGENT "AceWiki/1.0 (https://github.com/fortuna-computers/ace-of-clubs)"

// ---- URLs ---------------------------------------------------------------------------------------

// Each writes into out; 0, or -1 when it does not fit or lang/text is empty. Spaces in a title
// become `_` first, as the site does; every other byte outside A-Za-z0-9-_.~ is %XX.
int wiki_url_parse(char *out, size_t size, const char *lang, const char *title);
// The article's outline without its text (sections, langlinks, displaytitle), and one section's
// text by its API index (section=N includes its subsections) for section-by-section loading.
int wiki_url_outline(char *out, size_t size, const char *lang, const char *title);
int wiki_url_section(char *out, size_t size, const char *lang, const char *title, int index);
int wiki_url_suggest(char *out, size_t size, const char *lang, const char *text);
// Full-text search (20 hits with snippets) and one random article of the main namespace.
int wiki_url_search(char *out, size_t size, const char *lang, const char *text);
int wiki_url_random(char *out, size_t size, const char *lang);
// The page of an article on the site itself ("https://en.wikipedia.org/wiki/T"), for Copy Link
// and the web browser.
int wiki_url_page(char *out, size_t size, const char *lang, const char *title);

// ---- Answers ------------------------------------------------------------------------------------

typedef struct { char lang[WIKI_LANG_MAX]; char *title; } wiki_langlink;
typedef struct { int level; char *line; char *anchor; int index; } wiki_section;

typedef struct {
    char *title;              // plain text, redirects followed
    char *display;            // displaytitle with its tags removed
    char *html;               // the article's HTML (parse.text), NUL-terminated
    size_t html_len;
    wiki_langlink *langs;     int nlangs;
    wiki_section *sections;   int nsections;
} wiki_article;

// Read an action=parse answer. 0: *out filled (free it with wiki_article_free). -1: not usable
// (err says what: bad JSON, or the member that is missing). -2: the API answered with an
// error; err holds its code ("missingtitle"). -3: out of memory while parsing (a very big
// answer). *out is zeroed on failure.
int wiki_read_parse(const char *json, size_t len, wiki_article *out, char *err, size_t err_size);
// As wiki_read_parse for an answer without parse.text (wiki_url_outline's): html is "".
int wiki_read_outline(const char *json, size_t len, wiki_article *out, char *err, size_t err_size);
void wiki_article_free(wiki_article *a);

// The title in the other language: a pointer into a's langlinks, NULL when there is none.
const wiki_langlink *wiki_article_lang(const wiki_article *a, const char *lang);

// Read an opensearch answer: the suggested titles (*out: n malloc'd strings and the array;
// free with wiki_free_strings). 0, or -1 with err.
int wiki_read_suggest(const char *json, size_t len, char ***out, int *n, char *err, size_t err_size);
void wiki_free_strings(char **v, int n);

// Read a list=search answer into a small HTML page for the document view: a heading
// "Search: QUERY", then one link (/wiki/TITLE) and snippet per hit, or "No results." *html is
// malloc'd (NUL-terminated, *html_len bytes); *hits counts the results. 0, or -1 with err.
int wiki_read_search(const char *json, size_t len, const char *query, char **html, size_t *html_len,
                     int *hits, char *err, size_t err_size);

// Read a list=random answer: the title (title_size bytes). 0, or -1 with err.
int wiki_read_random(const char *json, size_t len, char *title, size_t title_size, char *err, size_t err_size);

// ---- Links --------------------------------------------------------------------------------------

typedef enum {
    WIKI_LINK_ANCHOR,     // "#x": scroll (anchor)
    WIKI_LINK_ARTICLE,    // open title (and anchor) in the current language
    WIKI_LINK_SKIP,       // a red link or a page outside the articles (but files): not followed
    WIKI_LINK_EXTERNAL,   // a file page (what a picture links to) or anything else: the web browser
} wiki_link_kind;

// What href means. title and anchor (percent-decoded, `_` as space in the title) are set for
// ARTICLE, anchor alone for ANCHOR; both are "" otherwise.
wiki_link_kind wiki_classify_link(const char *href, char *title, size_t title_size,
                                  char *anchor, size_t anchor_size);
