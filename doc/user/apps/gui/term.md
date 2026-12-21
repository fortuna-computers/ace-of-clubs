# term

![screenshot: a terminal window showing the date and two `ls -l` listings](img/term.png)

## What it does

A terminal in a window: it runs `sh` (or another command) and shows what it
prints. Open it from the Start menu.

`term` is an xterm-like terminal emulator (VT220 and xterm escape sequences,
colors, scrollback, mouse reports). The program inside runs on a pseudo-terminal,
so it behaves as it does on the serial terminal.

Closing the window ends the program inside it (it gets a hang-up); when the
program ends, the window closes.

## How to use it

```
term [-g ROWSxCOLS] [command [args...]]
```

From the Start menu, choose **Terminal** (the first entry, above the submenus). **File > New Terminal** opens another
one. Select text with the mouse; **Edit > Copy** and **Paste** use the
clipboard. **Edit > Clear Scrollback** forgets what scrolled off.

**View > Theme...** picks the [text theme](../../text-themes.md): colors, font, margin and
spacing. The pick is kept under the name of the command the terminal runs (`term` for the
shell, `cpm` for `term /sys/sh/cpm`) and starts as `dark`. A new font, margin or spacing keeps
the rows and columns by resizing the window, unless it is maximized.

**Edit > Settings...** opens a dialog for the cursor color, the cursor shape (block, underline,
bar), whether it blinks and the scrollback size (0 to 100000 lines). OK applies it to this window
at once and saves it in `[term]` for terminals opened afterwards; other open terminals keep
theirs. Cancel changes nothing. If the SD card is not in, the window still uses the new settings
and a message says they could not be saved.

Settings are in the `[term]` section: `scrollback` (lines kept, up to 100000), `cursor_color`
(0-15, default 6), `cursor_shape` (`block`, `underline` or `bar`) and `cursor_blink` (`yes` or
`no`). A bad value prints a warning on stderr and the default is used. Programs can still change
the cursor's shape and blink with escape sequences. The old keys `font`, `fg`, `bg`, `inset_h`
and `inset_v` are gone: the theme holds the font and colors, and its margin replaces the insets.

### Bell

A BEL character (`printf '\a'`) flashes the terminal's colors for a moment and
plays the system [beep](../shell/beep.md).

## Keys

| Key | Action |
|---|---|
| Ctrl+Shift+C | copy the selection |
| Ctrl+Shift+V | paste |
| everything else | goes to the program in the terminal |
