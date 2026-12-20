# term

![screenshot: a terminal window showing the date and two `ls -l` listings](img/term.png)

A terminal in a window: it runs `sh` (or another command) and shows what it
prints. Open it from the Start menu.

## What it does

`term` is an xterm-like terminal emulator (VT220 and xterm escape sequences,
colors, scrollback, mouse reports). The program inside runs on a pseudo-terminal,
so it behaves as it does on the serial terminal.

Closing the window ends the program inside it (it gets a hang-up); when the
program ends, the window closes.

## How to use it

```
term [-g ROWSxCOLS] [command [args...]]
```

From the Start menu, choose **Terminal**. **File > New Terminal** opens another
one. Select text with the mouse; **Edit > Copy** and **Paste** use the
clipboard. **Edit > Clear Scrollback** forgets what scrolled off.

**Edit > Settings...** opens a dialog for the terminal's look: a **scheme** (White on
black, Black on white, Green phosphor, Amber, or Custom when the colors match none), the
**font** (Change... opens the font dialog), the **foreground**, **background** and
**cursor** colors, the cursor shape (block, underline, bar), whether it blinks, the
scrollback size (0 to 100000 lines) and the insets (empty space around the text: the
side inset in characters at the left and the right of the text (the scroll bar stays at the window's right edge), the top inset
in lines above and below, each 0 to 20, shown in the background color). OK applies it to this window at once (a new font
or inset keeps the rows and columns by resizing the window, unless it is maximized) and saves it in
`[term]` for terminals opened afterwards; other open terminals keep theirs. Cancel changes
nothing. If the SD card is not in, the window still uses the new settings and a message
says they could not be saved.

Settings are in the `[term]` section: `font` (0-4 or the path of an `.fvf` font file), `fg` and `bg` (colors 0-15),
`scrollback` (lines kept, up to 100000), `cursor_color` (0-15, default 6),
`cursor_shape` (`block`, `underline` or `bar`), `cursor_blink` (`yes` or `no`),
`inset_h` and `inset_v` (0-20, default 0: characters at the left, lines at the top and
bottom). A bad
value prints a warning on stderr and the default is used. Programs can still change the
cursor's shape and blink with escape sequences. They apply to terminals opened
afterwards.

## Keys

| Key | Action |
|---|---|
| Ctrl+Shift+C | copy the selection |
| Ctrl+Shift+V | paste |
| everything else | goes to the program in the terminal |

## Bell

A BEL character (`printf '\a'`) flashes the terminal's colors for a moment and
plays the system [beep](../shell/beep.md).
