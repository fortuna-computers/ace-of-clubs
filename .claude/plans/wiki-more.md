# Plan: `wiki` images, section mode and tabs (17.15e, 17.15f, 17.15g1, 17.15g2)

Decisions: modules/apps/wiki.md "Wikipedia program (17.15)"; this plan adds only what the
code needs. Each subtask needs 17.15d. Read the file list in `modules/apps/wiki.md` first (or, once
it is developed, the Code map in `modules/apps/wiki.md`).

## 17.15e Images. Effort M.

`ui_view` asks for each image by `UI_IMAGE` when it comes within a view height of the
visible part, with `src` as written and a box `max_w x max_h` (`sdk/ui/ui_view.h:41-56`);
images in table cells (infoboxes) are never asked for and show `[alt]`, and a view has at
most 192 KB of card memory for pictures. So the program only answers requests.

**Resume from the stash.** A 2026-12-20 queue run built steps 1-5 (see `.claude/QUEUE_REPORT.md`
"17.15e") and stashed them as `queue: 17.15e skipped` (two stashes have that name: take the one
from 2026-12-20 10:32, `git log -g --format='%gd %cd %gs' refs/stash`; the 2026-12-19 one is an
older attempt and can be dropped. Its new files are stashed as untracked: list them with
`git stash show --include-untracked`). On the board every picture failed
with EMFILE: wiki holds about 15-16 fds when the first picture is asked for. So do step 0
first, in the kernel, then `git stash apply` the work and check it on the board.

0. Raise the limits: processes.md "fds per process: 32 (17.15e)" and networking.md "Socket
   and TLS limits (17.15e)". Its own commit, before the wiki work.
   - `kernel/proc.h:48` `PROC_FILES_MAX` 32; `kernel/net.h:212` `NET_TLS_MAX` 12;
     `kernel/sdkconfig.defaults`: `CONFIG_LWIP_MAX_SOCKETS=24`, add
     `CONFIG_LWIP_MAX_ACTIVE_TCP=24`, and fix their comment (it says 16 and 16). The build's
     sdkconfig is `build/sdkconfig` and is not regenerated from the defaults: run
     `make` after `rm build/sdkconfig` (or `make fullclean`) and check the three values
     in `build/config/sdkconfig.h`.
   - Visibility: kshell's (or `ps`'s, whichever is less code) output gains a line with
     how many of ESP-IDF's 64 descriptors are in use (files / sockets), so the split can be
     sized from a measurement later. Check first whether ESP-IDF exposes it
     (`esp_vfs_dump_fds` exists in `components/vfs`); don't reach into its private table.
   - Tests: `test/board/test_tls.py:250` holds 4 + 4 then expects ENFILE: make it 6 + 6.
     A board check that a process can open 29 files (fds 3..31) and the 30th gives EMFILE
     (find the existing EMFILE test first: `grep -rn EMFILE test/board`). Run the battery
     files that use poll, dup2, sockets and TLS (`grep -l` them), plus `boot`.
   - Docs (all say 16 fds, 16 sockets or 8 sessions): `doc/internals/networking.md:35,45`,
     `doc/developer/posix/socket.md:16`, `doc/user/oddities.md:31`,
     `doc/user/troubleshooting.md:46` (the tree walk depth), `doc/user/files.md:56`,
     `doc/user/apps/shell/sshd.md:57`, `doc/internals/modules/kernel-proc.md`; also
     `grep -rn "8 sessions\|16 open\|16 descriptors\|16 sockets" doc`.

1. In `wiki_clean` (pure, host-tested): for each `img`, pick the source: parse `srcset`
   (`URL 1.5x, URL 2x`), and with the `width` attribute as the 1x width, take the widest
   candidate whose width is at most `WIKI_IMG_MAX_W` (the view's text width at the widest
   window, 600 px; a constant); none fits -> `src`. Rewrite `src` to it (with `https:`),
   drop `srcset`. Never build a thumbnail URL of another width.
2. Second `http_fetcher` (parallel 2, 1 MB cap, the same pool) for images, tags = the
   request's index. `UI_IMAGE`: with `[wiki] images` off -> `ui_view_image_failed`; a cached
   URL -> `ui_view_set_image` at once; else queue it (at most 40 per article; past that,
   failed). A result: `img_convert(data, n, max_w, max_h, bg, Floyd-Steinberg, ...)`, but
   with `max_w` lowered to the image's own width so it is never scaled up (`img_info` first);
   SVG thumbnails are PNG already (`.svg.png`); an unknown format or HTTP error ->
   `ui_view_image_failed` and one stderr line naming the URL.
3. Converted image cache by URL, 512 KB in all, oldest evicted; shared by Back/Forward (and
   tabs in 17.15g2). A new article clears the image fetcher (answers to the old page are
   ignored by `ui_view` anyway: `ui_view_set_image` returns 0 for a changed page).
4. View > Images (check item, mirrors `[wiki] images` for the session; Options saves it).
5. Timing line gains `images N in N ms`. Doc page; COVERAGE hand check (an article with
   pictures, the lead image, a math formula as text, Back shows images from the cache).

Tests: srcset picking (1x only, 1.5x fits, 2x too wide, no width attribute -> `src`,
protocol-relative); the cache (hit, eviction by size) if it is its own pure file
`wiki_imgcache.[ch]`.

## 17.15f Section mode. Effort M.

1. With `[wiki] load = sections`: first call
   `action=parse&page=T&prop=sections|langlinks|displaytitle&redirects=1`, then
   `...&section=0&prop=text&disableeditsection=1&disablelimitreport=1` (both through the API
   fetcher, in that order). Sections: only level-2 entries (API `toclevel` 1) are loaded on
   their own; `section=N` uses the entry's `index`, and its answer includes its
   subsections.
2. `wiki_sections.[ch]` (pure): the article as an array of parts {heading, anchor, index,
   html or NULL}; `wiki_sections_html` builds the page: the lead, then each level-2 heading
   (`<h2 id=anchor>`) followed by its cleaned HTML, or by a placeholder paragraph with a
   link `#wiki-load-N` ("Load section") while not loaded. The dropped sections of
   `wiki_clean` (References, ...) are left out of the outline too.
3. A section loads when: its contents entry is clicked (load, then scroll to its anchor),
   its placeholder link is followed, or the view scrolls to within one view height of the
   placeholder (check on scroll/`ui_view_scroll` from a 250 ms timer while parts are
   missing). One section at a time, in that order of asking; on arrival, clean it, rebuild
   the page, `ui_view_set_html`, `ui_view_set_scroll` back to where it was (sections above
   the reader's position only grow below it, so the place holds).
4. The contents pane comes from the outline (the API sections), not from the view's headings.
   Find searches what is loaded; when parts are missing the status line says
   "Find: N sections not loaded". The article cache keeps the parts loaded so far.
5. Options' "Section by section" enabled. Doc page; COVERAGE hand check (a long article in
   both modes, timings compared in the commit message).

Tests (`test_wiki_sections.c`): outline from a sections fixture (level-2 only, indexes
kept, dropped names left out); page with no parts loaded (lead + placeholders), with one
loaded, with all; placeholder links parse back to the right part; a section answer cleaned
like a whole article.

## 17.15g1 `UI_LINK` carries modifiers and button (`sdk/ui`). Effort S.

Interface change (Andre's OK, wiki.md "Wikipedia program (17.15)"):

```c
// sdk/ui/ui_view.h
typedef struct {
    const char *target;   // as written in the document (was UI_LINK's whole argument)
    unsigned mods;        // UI_MOD_* held at the click or the Enter
    int button;           // the mouse button (as in the mouse event's field), 0 for Enter
} ui_view_link;
```

`UI_LINK`'s argument becomes `const ui_view_link *`, valid during the callback only.

1. `sdk/ui/view/ui_view.c:545`: fill it from the press/key event that followed the link
   (the press handler already knows the event; carry mods and button to the emit). Middle
   button: a press and release with the middle button on a link follows it too (today only
   the left button may; check the press code), with `button` saying which.
2. Every caller, in the same commit: `programs/wm/gopherwin/gopherwin.c`,
   `programs/wm/help/help.c`, `programs/wm/mdview/mdview.c`, `programs/wm/ide/ide_tabs.c`,
   `programs/tests/uidemo/uidemo.c`, `sdk/ui/test/test_ui_view.c` (grep `UI_LINK` again
   first; also `ui.so`'s Lua binding if it forwards links, and the plans not yet developed
   that name `UI_LINK`: web-browser.md, rss-app.md: add a line to each saying the argument is
   `ui_view_link`). Behavior of those programs does not change.
3. `sdk/ui/ui.h:233`'s comment, `doc/developer/gui/ui-view.md` (lines 61, 109, 245, 272 and
   the example at 306).

Tests: `test_ui_view.c`: a click with Ctrl held gives mods CTRL and button left; Enter on a
focused link gives button 0; a middle click follows the link with that button.

## 17.15g2 Tabs. Effort M. Needs 17.15g1.

1. A `ui_tabs` strip between the toolbar and the split, hidden with one tab. At most 8 tabs;
   the 9th is refused on the status line. Tab text: the article's title, cut to fit.
2. Ctrl+T: a new empty tab (the hint page), focus in the search field. Ctrl+W: close the tab
   (the last one closes the window, as Quit). Ctrl+Tab / Ctrl+Shift+Tab: next/previous.
   Ctrl+click or middle-click on an article link: open it in a new tab behind the current
   one (not switched to), fetched when the API fetcher is free. Article > Open in New Tab on
   the contents and suggestion lists too.
3. One `ui_view` for all: on a switch, save the scroll into the tab, set the shown tab's
   HTML (from the tab, or the article cache; if freed, fetch it again with a "Loading..."
   view) and restore its scroll; images come from the shared cache or are asked again.
   The tab's language drives the language items; new tabs take the language chosen last.
4. Memory: a hidden tab's HTML may be freed at any time: when the article cache needs room,
   and when a fetch or `ui_view_set_html` fails with ENOMEM (free hidden tabs' HTML, then
   retry once). Only the title, language, history and scroll stay.
5. A tab's fetch answers carry its tab id in the tag (tag = tab id << 8 | kind); answers for
   a closed tab are dropped. Switching tabs does not cancel a background tab's load.
6. Doc page (tabs, keys); COVERAGE hand check (8 tabs, switching keeps scroll, Ctrl+click,
   a freed tab reloads).

Tests: if the tab list logic (add, close, next/previous, freeing order: least recently
shown first) lives in a pure `wiki_tabs.[ch]`, host-test it: the cap, closing the shown tab
shows its right neighbour (else left), freeing picks hidden tabs only, least recently
shown first.
