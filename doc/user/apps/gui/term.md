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

Settings are in the `[term]` section: `font` (0-4), `fg` and `bg` (colors 0-15),
`scrollback` (lines kept, up to 100000), `cursor_color` (0-15, default 6),
`cursor_shape` (`block`, `underline` or `bar`) and `cursor_blink` (`yes` or `no`). A bad
value prints a warning on stderr and the default is used. Programs can still change the
cursor's shape and blink with escape sequences. They apply to terminals opened
afterwards.

## Keys

| Key | Action |
|---|---|
| Ctrl+Shift+C | copy the selection |
| Ctrl+Shift+V | paste |
| everything else | goes to the program in the terminal |
