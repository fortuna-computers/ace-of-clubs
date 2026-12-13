# Settings

![screenshot: the Settings window on the Background page](img/settings.png)

The place to change how the computer looks. Open it from the Start menu.

## What it does

One window with a list of pages on the left and the selected page on the
right. Under the page are three buttons: **Apply**, **Revert** and **Restore
defaults**. Changes stay in the window until you press **Apply**, which saves
them to `/sd/etc/system.conf` (see [Configuration](../../configuration.md)) and
applies them: the desktop and every open window repaint at once.

The pages:

- **Background**: the desktop's color, its pattern (none, dots or checker) and
  the pattern's color, with a preview.
- **Appearance**: a **theme** and every color of the menu bar, menus, title
  bars and windows, plus the font of the menu bar and title bars.

## How to use it

- Pick a page in the list. If the page you leave has changes not yet applied, a
  question asks: **Yes** applies them, **No** throws them away, **Cancel**
  stays on the page. Closing the window asks the same.
- **Apply** saves and applies the page. **Revert** goes back to the saved
  values. Both are off while the page has no changes.
- **Restore defaults** (after a Yes/No question) removes the page's settings
  from the SD card, so the built-in values count again, and applies them.
- **Appearance**: the **Theme** drop-down fills in all the colors; **Custom**
  appears when the colors match no theme. To change one color, pick its role in
  the list (the line shows its current value) and choose a number from 0 to 15
  in the drop-down at the right; the swatch shows the color. *Light bevel* and
  *Shadows* can also be **none**.
- Without an SD card, **Apply** says it can't save the setting and changes
  nothing.

### Themes

A theme is a file `NAME.conf` in `/sys/etc/themes` (built in: Classic, Dark and
High-contrast) or in `/sd/etc/themes` (yours; a file with a built-in's name
replaces it). It is written like `system.conf`, with the `[wm]` and `[ui]`
colors and `font`; a key it leaves out keeps its current value. The desktop's
keys and `clock_format` are not part of themes.

## Keys

| Key | Does |
|---|---|
| Up, Down | pick a page, or a role |
| Tab | move between the controls |
| Enter | press the focused button |
