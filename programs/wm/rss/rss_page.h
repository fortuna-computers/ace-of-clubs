// rss_page: the HTML the reader shows for one feed item (17.14b). Pure: no UI, no I/O.
#pragma once
#include <stddef.h>
#include <time.h>

#include "rss.h"

// The page of item i of d, for ui_view_set_html: the title (a link to the item's link when it
// has one), a line with the date (local time "%Y-%m-%d %H:%M", the raw text when the feed's
// date was not understood) and the author, a rule, the feed's picture (`<img>` of the item's `image`, only when the item's HTML has no `<img`), the item's HTML, and a note when the item
// was cut. Text is escaped. malloc'd (*len its length, may be NULL); NULL with ENOMEM, or
// EINVAL for a bad i.
char *rss_page_html(const rss_doc *d, int i, size_t *len);

// The text of the Date column for an item dated `date` (UTC time_t, 0 when the feed gave none), seen
// at `now`, in local time: "14:05" for today, "Dec 19 14:05" for another day of this year,
// "2025-12-19 14:05" for another year. With date 0, the feed's own text `raw` (cut to fit).
void rss_date_text(time_t date, const char *raw, time_t now, char *out, size_t size);

// One article of the Today feed: item `item` of feed `feed` (an index into the docs given).
typedef struct {
    int feed, item;
    time_t date;
} rss_today_ref;

// The items of docs[0..n) (NULL: a feed not loaded) dated on the same local day as `now`, newest
// first (equal dates keep the feed order, then the item order), at most `max` of them, into out.
// An item with date 0 is left out. Returns how many.
int rss_today_items(const rss_doc *const *docs, int n, time_t now, rss_today_ref *out, int max);
