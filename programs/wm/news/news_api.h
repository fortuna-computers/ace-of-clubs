// news_api: the Guardian Open Platform API as the news program uses it (17.16a). Pure: URL
// builders and JSON readers (cJSON), no I/O. Behavior: doc/user/apps/gui/news.md.
#pragma once
#include <stddef.h>
#include <time.h>

#define NEWS_API_DEFAULT_BASE "https://content.guardianapis.com"
#define NEWS_PAGE_SIZE 30

typedef struct { const char *name, *id; } news_section;   // id NULL: Latest (no section filter)
extern const news_section news_sections[];
extern const int news_section_count;

// URLs, malloc'd; NULL and errno (ENOMEM, or EINVAL for a NULL key/id or both a section and a
// query). base NULL: NEWS_API_DEFAULT_BASE. section_id and query are alternatives (both NULL:
// Latest). Whatever is not unreserved is %-encoded. page counts from 1.
char *news_url_list(const char *base, const char *key, const char *section_id,
                    const char *query, int page);
char *news_url_article(const char *base, const char *key, const char *id);

typedef struct { char *id, *title, *url, *trail; time_t date; } news_head;
typedef struct { news_head *v; int n, page, pages; } news_list;
typedef struct {
    char *id, *url, *headline, *standfirst, *byline, *main, *body;   // main: the picture (HTML)
    time_t date;
} news_article;

// 0, or -1 with err (when err_size > 0): "bad JSON at byte N", "API error: <message>",
// "no results field", "no content field". Missing optional fields become empty strings, not
// NULL; *out is empty after a failure. HTML stays HTML (trail, standfirst, body); titles are text.
int news_parse_list(const char *json, size_t len, news_list *out, char *err, size_t err_size);
int news_parse_article(const char *json, size_t len, news_article *out, char *err, size_t err_size);
void news_list_free(news_list *l);
void news_article_free(news_article *a);

// "https://www.theguardian.com/world/2026/dec/19/x?a=1#b" -> "world/2026/dec/19/x" (malloc'd);
// NULL if it is not a theguardian.com / www.theguardian.com / guardian.co.uk article URL
// over http or https, or has no path.
char *news_id_from_url(const char *url);
