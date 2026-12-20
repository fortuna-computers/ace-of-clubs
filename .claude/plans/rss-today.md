# Plan: RSS: a "Today" feed and full dates (18.13.1, 18.13.2)

Two tasks, each its own commit. Delete this file with the second.

Decision: `modules/apps/rss.md` "Today feed and dates (18.13)".

## Facts (checked)

- `programs/wm/rss/rss.c`: the window (three panes: feeds, items, the item); feeds in
  `app.feeds[BM_MAX]`, `app.nfeeds`, each with a parsed `doc` (`rss.c:77-78,141-160`);
  feeds file `.rss-feeds`, defaults `/sys/etc/rss/feeds` (`:38-40`).
- Items: `rss_item.date` is UTC `time_t`, 0 when missing; `date_raw` the feed's text
  (`sdk/rss/rss.h:20-21`).
- Date column: `DATE_W 124` (`rss.c:46`), columns at `:1097`; `date_text` (`:264-274`) writes
  `%Y-%m-%d %H:%M` (16 chars = 112 px in font 0) and the row also has the unread dot icon
  (`upload_dot`, `:985-995`), so the time is cut.
- The local time comes from `localtime_r`, with the zone from `clock.utc_offset`
  (`modules/kernel/clock.md`, 16.51).
- Host tests: `programs/wm/rss/test/` (`test_rss_page.c`, `test_rss_read.c`, ...).

## 18.13.2 The Date column shows the time (do first)

1. `date_text` gets the current time as an argument (testable): same local day -> `%H:%M`;
   same year -> `%b %d %H:%M` (`Dec 19 14:05`); other year -> `%Y-%m-%d`... keep
   `%b %d %Y` out: use `%Y-%m-%d %H:%M` for other years (fits once the column fits it).
   Move it into `rss_page.c` (pure, beside the item formatter at `rss_page.c:89`) if it fits there.
2. `DATE_W` from the font: `ui_text_width(list, "0000-00-00 00:00")` + the dot icon's width + gaps.
3. Host test: today, yesterday, a year ago, date 0 (the raw text), around midnight in a
   non-zero UTC offset.
4. Docs: `doc/user/apps/gui/rss.md` (the date column). Hand check (COVERAGE).

## 18.13.1 The Today feed

1. The feeds pane shows a first row `Today` (not stored in `.rss-feeds`, cannot be renamed,
   deleted or moved; its menu items disabled accordingly).
2. Selected: the items pane lists, from every feed whose `doc` is loaded, the items whose date
   is in today's local day, newest first; each row shows the feed's name in a column or as a
   prefix (`Feed: Title`: pick what fits the two columns; a third column `Feed` is fine).
   Unread dots and marking read work as in a feed (the read store is per feed: keep the item's
   feed index with it).
3. Refresh on Today refreshes every feed, then rebuilds the list as each one arrives.
4. Feeds not loaded yet: on opening Today, load the ones not loaded (as Refresh would), with
   the status line counting (`Loading feeds 3/8`).
5. A pure function `today_items(feeds, n, now, out, max)` in `rss_page.c` (or a new
   `rss_today.c` added to the module's Code map) for the host test: items across feeds, only
   today's, sorted, date 0 left out, the local-day boundary with a UTC offset.
6. Docs: `doc/user/apps/gui/rss.md`; `modules/apps/rss.md` Code map if a file is added.
   Hand check (COVERAGE): Today with two feeds that have items today.
