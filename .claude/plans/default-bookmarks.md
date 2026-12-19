# Plan: bookmark descriptions and default Gopher/FTP bookmarks (17.18a-c)

Goal: a first-time user of `gopherwin` and `ftpwin` finds a Bookmarks menu full of servers that
work and hold things the Ace can use, and can tell what each one is. Decision: ui.md
"Bookmark descriptions and ROM defaults (17.18)" (the field, the dialog change,
`bm_load_or_default`, the rule for picking sites). Builds on ui.md "Bookmarks list and Organize
dialog (17.2e)".

Three tasks, one commit each, in order: 17.18a (SDK: field, dialog, default loading), 17.18b
(`gopherwin` defaults), 17.18c (`ftpwin` defaults). 17.5f (`web` defaults, plan
`web-bookmarks.md`) also needs 17.18a.

Current code (read first): `sdk/util/bookmarks.[ch]` (397 lines; `add_line` at
`bookmarks.c:113` splits at the first tab, `clean_title` turns tabs into spaces),
`sdk/ui/bm/ui_bookmarks.c` (196 lines; `do_rename`, `DLG_W 420`, `DLG_H 280`), the tests
`sdk/util/test/test_bookmarks.c` and `sdk/ui/test/test_ui_bookmarks.c`, the glue
`programs/wm/gopherwin/gopher_marks.c` and `programs/wm/ftpwin/ftp_marks.c` (`marks_load` calls
`bm_load` on `$HOME/.gopher-bookmarks` / `$HOME/.ftp-bookmarks`).

## 17.18a SDK: description field, Edit dialog, `bm_load_or_default`. Effort M.

### Interface (`sdk/util/bookmarks.h`)
```c
#define BM_DESC_MAX 160   // bytes of a description, cut at a UTF-8 boundary

const char *bm_desc(const bm_list *l, int i);            // "" when none; NULL and EINVAL out of range
// Tabs and newlines become spaces, then cut at BM_DESC_MAX. "" clears it.
int bm_set_desc(bm_list *l, int i, const char *desc);

// Loads home_path like bm_load. When home_path does not exist (ENOENT on open), loads
// rom_path instead; *from_rom (may be NULL) says which. A missing rom_path too is an empty
// list and 0. Nothing is written: the caller's next bm_save goes to home_path as always.
int bm_load_or_default(bm_list *l, const char *home_path, const char *rom_path, bool *from_rom);
```
`bm_add` and `bm_rename` stay as they are (a new bookmark has no description).

### Steps
1. `bookmarks.c`: the entry gets `desc` (malloc'd, may be ""). `add_line`: after the URL's tab,
   the title runs to the next tab; the rest of the line is the description (cleaned like a title,
   `BM_DESC_MAX`). `bm_format` writes `URL\ttitle` and adds `\tdesc` only when desc is not empty,
   so a file without descriptions is written byte for byte as today. Raw (bad) lines unchanged.
2. `bm_load_or_default`: `bm_load(home)`; if the file is missing (check with `access` or the open's
   ENOENT before loading, whichever is plainer in `bm_load`'s code), `bm_load(rom)`. An error on an
   existing home file returns -1 with errno as `bm_load` does (no fallback: the user's file wins
   even when it is broken).
3. `ui_bookmarks.c`:
   - Under the list, two read-only lines (labels): the selected row's URL (`bm_url_display`, cut
     with "..." to the width) and its description (wrapped to at most 2 lines, cut with "...").
     Empty when no row is selected. Updated in `sync_buttons` (called on every selection change).
     `DLG_H` grows to fit (about 280 + 3 text lines; check it still fits a 640x480 screen with the
     WM's frame).
   - "Rename..." becomes "Edit...": a small modal dialog "Edit Bookmark" with the URL shown as a
     label (password hidden), a "Name:" field and a "Description:" field (`ui_field_new`), OK and
     Cancel; OK calls `bm_rename` and `bm_set_desc`, then refills and saves as today. Keep it in
     `ui_bookmarks.c` as a static function; if `ui_input_box_run`'s code has a layout helper
     usable for two fields, reuse it, else plain widgets with `UI_BOX_MARGIN`/`UI_BOX_GAP`.
4. Docs: `doc/developer/util.md` (bookmarks: the third field, `bm_desc`, `bm_set_desc`,
   `bm_load_or_default`, `BM_DESC_MAX`); `doc/developer/gui/ui.md` (`ui_bookmarks_run`: the URL
   and description lines, Edit...); `doc/user/apps/gui/gopher.md` and `ftp.md` Bookmarks sections:
   Rename... is now Edit..., the description, the file format's third field. Module file
   `modules/apps/ui.md`: the Code map line for `ui_bookmarks.h` says Edit dialog.

### Tests
- `test_bookmarks.c`: a line with a description parses (title and desc split at the second tab);
  a third tab inside the description becomes a space; a two-field line has desc ""; format
  writes `\tdesc` only when set (a list without descriptions round-trips byte for byte);
  `bm_set_desc` cleans tabs/newlines, cuts at 160 bytes on a UTF-8 boundary (a 2-byte char
  across byte 160), "" clears it, a bad index is EINVAL; `bm_desc` out of range is NULL/EINVAL.
- `bm_load_or_default` (temp files): home present -> home's entries, `from_rom` false, the ROM
  file not read (give it different entries); home present but empty -> empty list, not the ROM;
  home missing -> the ROM's entries, `from_rom` true; both missing -> empty, 0; a `bm_save` after
  loading the ROM writes home with every default (and its descriptions); `from_rom` NULL is fine.
- `test_ui_bookmarks.c`: the button is labelled Edit...; the URL and description labels follow
  the selection (and are empty with no selection), if the test harness can read a label's text;
  the existing tests still pass.
- Board: none new (the dialog is a hand check, COVERAGE "Checks by hand": Edit and the
  description lines in `gopherwin`'s Organize dialog).

## 17.18b `gopherwin` default bookmarks. Effort S.

1. Re-check the list below from the PC first (`curl -s --max-time 20 URL`): each must answer with
   a menu of non-`i` items; drop one that fails and say so in the commit message.
2. `programs/etc/gopher/bookmarks`: the list below in the file format (URL, tab, title, tab,
   description), UTF-8, in this order. Add `etc/gopher` to `rom_subdirs`
   (`kernel/main/rom.cmake:283`, next to `etc/httpd`).
3. `gopher_marks.c` `marks_load`: `bm_load_or_default(m.list, m.path, "/sys/etc/gopher/bookmarks",
   &rom)`; log one stderr line when the defaults were loaded (`gopherwin: bookmarks: defaults
   from /sys/etc/gopher/bookmarks`). Nothing else changes (saving already goes to `m.path`).
4. Docs: `doc/user/apps/gui/gopher.md` Bookmarks: the defaults, where they come from, that a
   change saves the list to `$HOME` so deleted defaults stay deleted, how to get them back
   (delete `$HOME/.gopher-bookmarks`). Module file `modules/apps/gopher.md` Code map: the ROM file.

| Title | URL | Description |
|---|---|---|
| Floodgap: Gopher home | `gopher://gopher.floodgap.com/1/` | Start page of Gopherspace, with links to everything else. |
| Veronica-2: search Gopher | `gopher://gopher.floodgap.com/1/v2` | Search engine for all Gopher servers. |
| Floodgap news feeds | `gopher://gopher.floodgap.com/1/feeds` | VOA, Wikinews, Democracy Now! and more, day by day, as text. |
| Floodgap weather | `gopher://gopher.floodgap.com/1/groundhog` | Weather for world cities and the US, as text. |
| Floodgap fun and games | `gopher://gopher.floodgap.com/1/fun` | xkcd, a Figlet banner maker and small games. |
| Hacker News | `gopher://hngopher.com/1/` | The Hacker News front page and its comment threads. |
| Gopher Lawn: directory | `gopher://bitreich.org/1/lawn` | Gopher servers sorted by topic. |
| Bongusta: phlog digest | `gopher://i-logout.cz/1/bongusta/` | Latest posts from about 70 Gopher blogs (phlogs). |
| SDF Gopherspace | `gopher://sdf.org/1/` | Pages of thousands of SDF public-access Unix members. |
| Cosmic Voyage: sci-fi | `gopher://cosmic.voyage/1/` | Shared science-fiction story written by its members. |
| Gopher wayback 2007 | `gopher://mozz.us/1/wayback` | An archive of Gopherspace as it was in 2007. |
| quux.org archives | `gopher://gopher.quux.org/1/` | Old archives, mailing lists and a book. |

Tested 2026-12-19 from the PC: all answered. Dropped then: Gopherpedia, gopher.pglaf.org,
port70.net, muffinlabs.com (timeout), gopherddit, tilde.team (no answer), MetaFilter (posts are
web links), gopher.club (a copy of SDF), Bitreich's root (asks for a password).

### Tests
- Board `gopherwin.t`: `/sys/etc/gopher/bookmarks` exists, every line has two tabs with text
  between (`grep -c` of good lines equals `wc -l`); with `HOME` an empty temp folder, the window
  starts, stderr has the "defaults from" line, and after it closes there is still no
  `.gopher-bookmarks` (loading writes nothing). The existing bookmark block (a HOME file with bad
  lines) must not log the defaults line.
- Hand (COVERAGE "Checks by hand", `gopherwin.t`): the menu lists the 12 titles; open each; the
  Organize dialog shows each description; delete one, restart, it stays deleted.

## 17.18c `ftpwin` default bookmarks. Effort S.

Same steps as 17.18b with `programs/etc/ftp/bookmarks`, `etc/ftp` in `rom_subdirs`,
`ftp_marks.c`, `/sys/etc/ftp/bookmarks`, `doc/user/apps/gui/ftp.md`, `modules/apps/ftp.md`.
Re-check from the PC with `curl -s --max-time 25 --list-only URL` (anonymous listing works) and
one download each (`curl -s -o /dev/null -w '%{http_code}' FILE`, 226 = done).

| Title | URL | Description |
|---|---|---|
| Modland: tracker music | `ftp://ftp.modland.com/pub/modules/` | The largest archive of MOD music, by format then artist. Protracker plays in Player. |
| Scene.org: demoscene | `ftp://ftp.scene.org/pub/` | Demoscene music competitions, ASCII and pixel art. |
| NVG: music modules | `ftp://ftp.nvg.ntnu.no/pub/sounds/` | Classic .mod files sorted A-Z, and samples. |
| NVG: Sinclair ZX archive | `ftp://ftp.nvg.ntnu.no/pub/sinclair/` | ZX Spectrum and ZX81 pictures, sounds and documents. |
| Zimmers: Commodore | `ftp://ftp.zimmers.net/pub/cbm/` | C64 and other Commodore documents, FAQs and programming. |
| FUNET: documents | `ftp://ftp.funet.fi/pub/doc/` | Text files: humour, IOCCC (obfuscated C), law, FAQs. |
| FUNET: books by author | `ftp://ftp.funet.fi/pub/doc/literary/by-author/` | Carroll, Dickens, Conan Doyle, Melville, Stoker, Twain, Wells... |
| Project Gutenberg | `ftp://ftp.mirrorservice.org/sites/ftp.ibiblio.org/pub/docs/books/gutenberg/` | 70,000 free books as .txt. Book 1342 is in 1/3/4/1342/; GUTINDEX.2026 lists new ones. |
| Usenet FAQs | `ftp://ftp.nluug.nl/pub/documents/faq/` | 534 classic Usenet FAQs, the C FAQ among them. |
| RFC Internet Standards | `ftp://ftp.rfc-editor.org/in-notes/std/` | The Internet Standards (TCP, IP, SMTP...) as text. |
| Rebex: test server | `ftp://demo:password@test.rebex.net/` | A tiny read-only server for trying ftpwin. |

Tested 2026-12-19 from the PC: all listed and downloaded (Pride and Prejudice, 738 KB, in 3 s).
Gutenberg's other mirror if this one fails: `ftp://ftp.gwdg.de/pub/misc/gutenberg/`. Dropped:
Aminet, SUNET, ibiblio direct, CPAN, lua.org, ox.ac.uk, trailing-edge, whtech, OBI
(`ftp.std.com`), etext.org, HEAnet (dead); GNU, NetBSD, ICM, NLUUG/LIP6 roots (OS and software
mirrors); NCBI (genome data); Brown, EMIS (PostScript, PDF); zx.net.nz (DOS/Windows software);
RFC folders `in-notes/` (41,000 entries) and NVG's (`.txt.Z` only).

### Tests
- Board `ftpwin.t`: as 17.18b (ROM file lines, defaults line on stderr with an empty HOME, no
  `.ftp-bookmarks` written).
- Hand: open each default; Modland's `Protracker/` (about 7,400 folders) lists without running
  out of memory (if it fails, note it in COVERAGE and open a task; the bookmark itself stops one
  level above); play a MOD from Modland or NVG; open a Gutenberg `.txt`; the Rebex password is
  never shown.

## Open
- Sites change: a broken default is fixed by editing the ROM file (no code).
- No Brazilian Gopher or FTP site was found that works.
