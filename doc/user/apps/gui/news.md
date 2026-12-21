# News

## What it does

The Guardian's headlines and articles in a window, through the [Guardian Open Platform](https://open-platform.theguardian.com/)
API. The Start menu has it under Internet > News. The text is English only.

```
news
```

It takes no arguments: a bad one prints `usage: news` and exits 2. Without the window manager it
prints `news: can't reach the window manager: ...` and exits 1.

## How to use it

### The API key

The Guardian wants a key with every request. The program reads it from the setting
`news.api_key` ([configuration](../../configuration.md)). The built-in value is `test`, the
Guardian's shared test key, which the Guardian may stop honoring (it did on 2026-12-19) and which
has a low rate limit. Get your own free developer key at
<https://open-platform.theguardian.com/access/> and set it with **News > API Key...** or
`config set news.api_key KEY`.

An empty key, or an answer of 401 or 403, opens a message box that says this. A 429 (rate limit)
only puts a message on the status line.

### The window

```
+-----------------------------------------------------+
| [ search words                          ] [ Search ]|
| Latest   | Time   Headline                          |
| World    | 10:00  First headline                    |
| UK       | 18 Dec Second                            |
| ...      | ...    More...                           |
|          |------------------------------------------|
|          | The article                              |
+-----------------------------------------------------+
| 30 headlines, 12 KB, 0.9 s                          |
+-----------------------------------------------------+
```

- **Sections:** Latest, World, UK, US, Politics, Business, Technology, Science, Environment,
  Sport, Football, Culture, Film, Music, Books, Opinion, Life & style. Picking one fetches its
  newest headlines (30 a page) and clears the search box.
- **Headlines:** the time (`HH:MM` for today, else day and month) and the headline. The last row,
  **More...**, appears while the API has more pages: selecting it adds the next page.
- **Search:** type words and press Enter (or Search). It covers every section. An empty box goes
  back to the selected section.
- **Article:** selecting a headline shows its headline, standfirst, byline and date, the text and a
  link to theguardian.com. The last 20 articles stay in memory, so going back to one is instant.
  The article's main picture comes before the text. Pictures are fetched one at a time after the
  article (at most 40 an article, 1 MB a file; a 512 KB cache keeps the converted ones) and shown
  at the window's width; one that can't be fetched or read stays as a placeholder (the reason is
  in the log, `news: image URL: reason`). A link to another Guardian article opens in the window
  itself; other links open in the Web browser when `/sys/wm/web` is installed.
- **Status line:** `Loading World... 12 KB` while a request runs, then `30 headlines, 12 KB, 0.9 s`
  or the error.

### For tests

`NEWS_API_URL` replaces `https://content.guardianapis.com` (for example `http://127.0.0.1:5302`
with `nc -l`). The program logs one line per request on stderr, without the key:
`news: GET /search?...: 200, 12345 bytes, 900 ms`, or `news: /search?...: <error>`.

### What it doesn't do

Back and forward, an edition setting, a switch to turn pictures off, and sections beyond the table above.

## Keys

| Menu | Item | Key |
|---|---|---|
| News | Refresh | F5 |
| News | Stop | Esc |
| News | API Key... | |
| News | Quit | Ctrl+Q |
| Article | Open in Browser | Enter on a headline |
| Article | Copy Link | |
| View | Theme... | |
| Help | News Help | |

One request runs at a time; a new one stops the running one.
