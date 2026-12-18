# Plan 17.1h2: type icons in gopherwin's menus

Goal: in `gopherwin`, every menu item shows a small icon for its type in place of
the text label (`[DIR]`, `[TXT]`...). The terminal client `gopher` keeps the text.

Needs 17.1h1 (plan `md-inline-images.md`): pictures no taller than a line sit
inline in `ui_md`, and one `src` is asked once per page.

Layer: the program `programs/wm/gopherwin/` only. `sdk/gopher` is unchanged.

## Decisions

`modules/apps/gopher.md` "Gopher type icons (17.1h)". What the code needs
beyond it:

- **Markdown per item:** `gmd_menu` writes `![ALT](icon:NAME) ` (picture, one
  plain space) where it now writes the escaped label and a space
  (`programs/wm/gopherwin/gopher_md.c:163-164`). The rest of the line
  (`[text](<url>)` or the plain text of a non-selectable item) is unchanged.
- **ALT** is the label from `gopher_type_label` with its brackets and spaces
  removed: `[DIR]` -> `DIR`, `[ ? ]` -> `?`, unknown type `Z` (`[ Z ]`) -> `Z`.
  It goes through `put_text`, so `?` and other punctuation are escaped. So a
  failed icon shows `[DIR]` as before, and Copy and Find see `[DIR]`.
- **Info lines (`i`):** the indent becomes 3 NBSP (an icon is 2 cells in every
  built-in font: 12 px over 6, 7 or 8 px cells; plus the space), not 6
  (`gopher_md.c:157-159`). An empty info line stays one NBSP.
- **Icon names**, by type (mirror `sdk/gopher/gopher_menu.c:13-29`'s table):
  `1` dir, `0` txt, `7` search, `h` www, `3` err, `9` `5` `d` bin, `g` `I` `p`
  img, `s` snd, `8` `T` tel, `2` cso, any other: unknown. (`p` is not in the
  SDK table; gopherwin's `is_image_type` treats it as an image.)
- **Icons:** 12x12, the palette's indices 0-15 (`doc/developer/formats.md`
  "The palette": bit 3 red, bits 2-1 green, bit 0 blue; 0 black, 15 white).
  Each is 12 strings of 12 characters in a table (Representation: the art is
  data), one character per pixel: `.` transparent, and a letter per color
  (the file says which; e.g. `k` 0 black, `b` blue, `g` green, `r` red,
  `y` yellow, `w` 15 white, `d` a dark color for outlines). Look:
  dir a yellow folder; txt a white page with dark lines; search a magnifier;
  www a blue and green globe; err a red disc with a white X; bin a white page
  with `01` marks; img a framed picture (sky, green hill); snd a black note;
  tel a dark monitor with a green prompt; cso a person card; unknown a white
  page with a `?`. Outlines dark so they show on the view's light field
  color; don't use the field color as a fill.
- **FVB:** built in memory: the 9-byte header (`FB`, version, width 12,
  height 12, transparent color, format 0; `doc/developer/formats.md` "FVB
  images") and 72 bytes of pixels (two per byte, first in the upper 4 bits).
  The transparent index is one color no icon uses (pick it and say so in the
  file). Written by gopherwin itself: `sdk/image`'s encoder is private
  (`sdk/image/image_priv.h`), and 81 bytes need no library.
- **Answer:** `on_image` (`programs/wm/gopherwin/gopherwin.c:731`) first checks
  `src` for the `icon:` prefix: a known name -> `ui_md_set_image` with that
  icon's FVB (built once at start, or on first use; kept for the program's life;
  `ui_md_set_image` copies). An unknown name -> `ui_md_image_failed`. Only
  then the image-page path (`app.img_page`) as today. A server cannot forge
  `icon:`: `gmd_menu` escapes every `!` and `[` of server text
  (`put_text`, `gopher_md.c:112`), and a link URL is never an image `src`.

## Steps

1. New `programs/wm/gopherwin/gopher_icons.[ch]` (pure, host-testable):
   - `const char *gicon_name(char type)`: the table above.
   - `const void *gicon_fvb(const char *name, size_t *n)`: the FVB of an icon
     name, or NULL for an unknown name. Built from the art table into static
     buffers (once).
   Check that `rom.cmake` picks up the new `.c` for `gopherwin` (the folder's
   own sources; see how `gopher_md.c` gets in).
2. `gopher_md.c`: `gmd_menu` as in Decisions; an alt helper that strips the
   label's brackets and spaces.
3. `gopherwin.c` `on_image`: the `icon:` branch first.
4. `doc/user/apps/gui/gopher.md`: the page drawing (:32, `[DIR] Software`)
   and "Page" (:43) say each item shows an icon for its type; a table of the
   eleven icons' meanings (dir, txt, search, www, err, bin, img, snd, tel, cso,
   unknown) with the type letters; the item-type table (:59-69) names the
   types by word, and keeps `[DIR]`-style labels only where the status line
   still prints them ("Can't open [TYPE] items", "Not yet: [LABEL]").
   `doc/developer/gopher.md` is unchanged (the SDK keeps its labels).
5. `test/host.mk` (:341-345): add `gopher_icons.c` to `test_gopher_md_SRC`,
   or a new `test_gopher_icons` if that reads clearer.
6. `.claude/modules/apps/gopher.md` Code map: add `gopher_icons.[ch]` and the `icon:`
   branch of `on_image`.
7. COVERAGE "Checks by hand" ("Gopher window"): the icons' look on the
   board (each kind on a real menu, e.g. `gopher://gopher.floodgap.com`),
   and that info-line art still lines up with item text.
8. Remove this plan; TASKS.md row 17.1h2 -> done; commit.

## Tests

`test_gopher_md.c` (update the expected menu output; it runs through
`md_doc.c`):
- A `1` item gives `![DIR](icon:dir) [text](<gopher://...>)`; the doc has one
  image with `src` `icon:dir`, alt `DIR`, before the link.
- `7` gives alt `?` (escaped in the Markdown, `?` in the parsed alt).
- Unknown type `Z` gives `icon:unknown`, alt `Z`; a control byte type gives
  alt `?` (from `gopher_type_label`).
- `p` gives `icon:img`; `5`, `9`, `d` give `icon:bin`; `8`, `T` give `icon:tel`.
- A non-selectable `3` item: icon, then plain text (no link).
- An info line: 3 NBSP then the text; an empty info line one NBSP; no image.
- Server text holding `![x](icon:dir)` stays text (no image in the doc).

`gopher_icons` (host):
- Every name of `gicon_name` (all type letters of the table and an unknown)
  has an FVB: 81 bytes, `FB`, 12x12, format 0, the transparent index set.
- Every art row is exactly 12 characters, and every character is in the
  color key (catches typos in the art).
- `gicon_fvb("nope")` is NULL.

Board: `test/board/gopherwin.t` keeps passing (it checks the window
opens and fetches; icons are not seen by it). Looks: hand check (step 7).

## Effort

S (~200-300 lines with tests, most of it icon art).

## Open

- The tiny5 font (9 px lines): 12 px icons are taller than its lines, so
  `ui_md` shows them on lines of their own (OPEN_QUESTIONS "Gopher GUI (17.1)").
