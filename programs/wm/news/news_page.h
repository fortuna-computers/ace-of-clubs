// news_page: the HTML the news window shows for one article (17.16b). Pure: no UI, no I/O.
#pragma once
#include <stddef.h>

#include "news_api.h"

// The page of article a, for ui_view_set_html: <h1> with the headline (the title when the
// article has none), the standfirst as given (HTML), a line "byline, date" (date in local time
// "%Y-%m-%d %H:%M"; left out when 0, and the line when both are empty), a rule, the main picture (HTML, when set), the body (HTML),
// a rule and a link "Read on theguardian.com" to the article's url (left out when it has none).
// Plain text is escaped. malloc'd (*len its length, may be NULL); NULL with ENOMEM, or EINVAL
// for a NULL article.
char *news_page_html(const news_article *a, size_t *len);
