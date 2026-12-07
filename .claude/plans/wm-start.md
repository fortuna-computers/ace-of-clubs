# Plan: task 9.1.2, Start menu, clock, Wi-Fi icon, reboot and halt

A DEVELOP session follows this plan alone; ask Andre before departing from
it. **Needs 9.1.1 built** (`.claude/plans/wm-menus.md`: the bar, the menu
machinery `wm_menu`, `wm_menubar.c`, the theme). Read first: `doc/wm.md`,
`programs/wm/wm.h`, `.claude/modules/apps/gui.md`, DECISIONS "WM menu bar
(9.1.1)" and "WM Start menu (9.1.2)", `.claude/modules/kernel/processes.md`
for the shutdown part.

## Goal

The bar's own parts, drawn by the WM:
- At the left, in the 24-px gap 9.1.1 left, the **Ace of Clubs icon** (a
  small playing card with a club). It opens the **Start menu**: fixed items
  plus the programs listed in `start.menu` files, which the WM launches.
- At the right, a **Wi-Fi icon** (with a red line across when not connected)
  and a **clock** (`14:32`), each opening a small info drop-down.
- Two new kernel calls, **`ace_reboot()`** and **`ace_halt()`**, which shut
  the system down cleanly. Commands `reboot` and `halt` use them, and so do
  the Start menu's Restart and Turn off.

## Decisions (Andre, 2026-12-07)

1. **The program list is a menu file**, INI-like (the rules of
   `system.conf`): `/sys/etc/start.menu` (built in) then `/sd/etc/start.menu`
   (the user's, appended). Read each time the Start menu opens, so edits
   show at once.
2. **Fixed items:** About Ace of Clubs, kshell, Quit GUI, Restart, Turn off.
   **Quit GUI only when the WM was started from sh.** In 9.6, init starts
   the WM with `-s` ("session": started by init), and then Quit GUI is left
   out. Ctrl+Alt+Backspace keeps working either way.
3. **Launched programs' stdout and stderr are the WM's own stderr.** Their
   stdin is empty (reads give end of file).
4. **Quitting the GUI ends the programs the WM launched** (as `kill` does),
   then the WM exits. Programs started from sh get `ECONNRESET` as today.
5. **Clock:** 24-hour `HH:MM` by default. `[wm] clock_format` (a `strftime`
   string) changes it. `--:--` while the clock isn't set.
6. **Clicking the clock or the Wi-Fi icon opens an info drop-down**: the full
   date; the network name, IP address and signal, or why it isn't
   connected. Info only (disabled-style items); configuring Wi-Fi is 9.4's.
7. **No desktop icons** in 9.1. The Start menu is the launcher.
8. **The Ace icon is a small card image** (about 12×14: white card, black
   edge, black club), built into the WM, uploaded to a WM image slot at
   setup and after kshell (LOST).
9. **Turn off = a safe state only:** no deep sleep. The system shuts down
   cleanly, says "You can turn off the power now." on the screen, and idles.
   Only RESET or a power cycle starts it again.
10. **The kernel does the shutdown** (`ace_reboot()`, `ace_halt()` in
    `<ace/proc.h>`, new ABI v1 entries), so any caller (sh, the WM, a future
    settings app) gets the same clean shutdown.

## Start menu

Top to bottom:

```
About Ace of Clubs
-
<start.menu entries; its [sections] are submenus>
-
kshell
Quit GUI           (left out with -s)
Restart...
Turn off...
```

**`start.menu` format** (same rules as `system.conf`, see
`.claude/modules/kernel/config.md`, "Format"):
- `Label = command line` is an entry; `[Name]` opens a submenu (entries
  until the next `[...]`); a line `-` is a separator; `#` and `;` start
  comments; blank lines are ignored.
- Entries before any `[...]` go at the Start menu's top level.
- `/sd`'s file comes after `/sys`'s: its top-level entries follow /sys's
  top-level ones, and a section with the same name as one in /sys merges
  into it (its entries appended). A missing file is empty.
- Bad lines (no `=`, an empty label, a label over 40 bytes, an empty
  command) are skipped and logged on the WM's stderr with file and line:
  `wm: /sd/etc/start.menu:4: no '=' (Label = command); line skipped`.
- Past the menu limits (9.1.1: 255 items, submenus one level deep) the rest
  is left out with one log line.

`programs/etc/start.menu` (new, in `/sys/etc` like `system.conf`) ships with
a comment header and the GUI programs that exist: `[Demos]` with
`WM demo = /sys/tests/wmdemo`.

**Launching:** the command line is split on spaces and tabs (no quoting,
provisional). The first word must be an absolute path (provisional; logged
otherwise). The WM uses `posix_spawn` with its own environment and current
directory. stdin is the read end of a pipe whose write end the WM closes at
once; stdout and stderr are the WM's fd 2. The WM keeps the launched pids
and reaps them with `waitpid(-1, WNOHANG)` in its loop, logging
`wm: started pid 12: /sys/tests/wmdemo` and `wm: pid 12 exited (0)`. A spawn
that fails shows a WM dialog: "Couldn't start /sys/foo: No such file or
directory".

**Fixed items:**
- **About Ace of Clubs:** a WM-owned normal window (frame, close box, theme
  colors): "Ace of Clubs", the ABI version (`ACE_API_VERSION`), uptime
  (`CLOCK_MONOTONIC`), the IP address (or "not connected"), the number of
  processes (`ace_proc_list`). Free memory only if an existing call gives
  it. Otherwise leave it out and record it as an open question; don't add a
  call without asking. Closed by its close box, Esc or Enter.
- **kshell:** `ace_kshell()`. The WM recovers afterwards as it already does.
- **Quit GUI:** like Ctrl+Alt+Backspace, plus ending the launched programs.
  When some are running, a confirmation first: "Quit the GUI? 2 programs
  will be closed." [Cancel] [Quit].
- **Restart… / Turn off…:** a confirmation ("Restart the computer?",
  "Turn off the computer?") [Cancel] [Restart]/[Turn off], then
  `ace_reboot()` / `ace_halt()`.
- **Dialogs** are WM-owned normal windows, centered, drawn with the theme:
  a message line and two buttons. Enter confirms, Esc and the close box
  cancel, and a click on a button picks it. One dialog at a time (a second
  request while one is open is ignored).

**Window budget:** the WM now keeps up to 4 card windows of its own (the
bar, two open menus, one dialog or About). WELCOME's max windows becomes the
card's minus 4 (9.1.1 had minus 3).

## The bar's right side

- **Clock:** `strftime(clock_format)` of local time, right-aligned with a
  6-px margin. Redrawn when the minute changes: the loop's poll timeout
  includes the time to the next minute (plus a second when the format has
  `%S`, a corner case). "Not set" is when `time()` is before 2026-01-01
  (provisional): it shows `--:--`. Click: a drop-down with
  `%A, %d %B %Y` (and the time with seconds, taken when it opens), info only.
- **Wi-Fi icon:** a 13×9 fan bitmap in `bar_text`, left of the clock. The
  WM polls `ace_wifi_status` every 2 s (provisional) and redraws only on a
  change. `ACE_WIFI_CONNECTED` shows the icon. Any other state shows it with
  a red (color 8) diagonal line across. Click: a drop-down with the SSID
  ("No network saved" when empty), the state (Connected, Connecting…,
  Off, Idle), IP address, signal in dBm, `last_error` when set. Info only.
- **Keyboard (extends 9.1.1):** the bar's titles, for Left/Right and F10,
  run Ace, program titles, Wi-Fi, clock (wrapping). F10 opens the first
  program title when the focused window has menus, else the Ace menu.
- Program titles that don't fit between the Ace icon and the Wi-Fi icon are
  left out (9.1.1's open question).

## Kernel: `ace_reboot()`, `ace_halt()`

`<ace/proc.h>`: `int ace_reboot(void); int ace_halt(void);`. Neither returns
on success. -1 with `EBUSY` if a shutdown is already under way. A new
`symbols.txt` entry each, and `syscalls.md`'s table.

Shutdown sequence, one function in the kernel (where it fits best,
probably `kernel/proc/`, for example `proc_shutdown.c`, with the steps
calling the owning modules' interfaces):
1. Log `shutdown: reboot` / `shutdown: halt` on the debug console.
2. End every process except the caller as `kill` does (exit code 137),
   wait for them (proc's 2-s force stop covers the busy ones), then the
   caller itself. Init (pid 1) is ended here too: this is the only path
   that does that.
3. Sync and unmount `/sd` (`fs` module) so nothing is lost.
4. Wi-Fi off **without** writing `wifi.enabled` (it must stay as the user
   set it for the next boot).
5. The graphics card back to terminal mode (gfx/gpu), so the message shows.
6. Reboot: `esp_restart()`. Halt: print "You can turn off the power now." on
   the terminal (screen and UART) and the debug console, then idle forever
   (the task blocks; no deep sleep).

Commands: `programs/reboot/` and `programs/halt/` (tiny; `-h` usage; no
confirmation, like Unix). Lua: `ace.reboot()` and `ace.halt()` in
`programs/lualib/ace.so`, for consistency with the other `ace_*` calls.

## Steps

1. Kernel shutdown, `ace_reboot`/`ace_halt`, `reboot`/`halt` commands, Lua
   functions; board tests (below).
2. `wm_startmenu.{h,c}` (host-tested): parse `start.menu` text (both files)
   into 9.1.1's `wm_menu` items plus a table id → command line; split a
   command line into argv. `programs/etc/start.menu`.
3. Ace icon image (built in), Start menu in the bar (fixed items + file),
   launching and reaping, `-s`, Quit GUI ending launched programs.
4. Dialogs and About.
5. Clock and Wi-Fi icon with their drop-downs, `clock_format` key (default in
   `system.conf`), keyboard order.
6. Docs: `doc/wm.md` (the Start menu, `start.menu` format, `-s`, the bar's
   right side, `clock_format`), `.claude/modules/apps/gui.md`,
   `.claude/modules/kernel/processes.md` (shutdown), `syscalls.md`,
   COVERAGE.md.

## Tests

Host (`make test`):
- `start.menu` parsing: entries, separators, sections as submenus, comments
  and blank lines; /sd appended and same-named sections merged; each bad
  line skipped with its file:line message; an empty or missing file; past
  the limits; CR LF.
- Command-line split: one word, several, runs of spaces and tabs, leading
  and trailing spaces; a relative first word is refused.
- Clock text: `%H:%M`, a custom format, the "not set" rule.
- Wi-Fi drop-down text from an `ace_wifi_status_t` (connected, connecting
  with `last_error`, off, no network saved), if built as a pure function.

Board:
- `test_destructive.py`: `reboot` from sh: the board boots again (boot
  banner, then sh's prompt), and a file written just before with `echo >`
  on /sd is intact. `halt`: the terminal shows "You can turn off the
  power now.", and no prompt comes back. Then the runner resets the board
  (RTS pulse, as it already does) and checks it boots.
- `programs.t`: `reboot -h` / `halt -h` print usage (exit 2), so the
  commands exist without running them.
- `lua.t` (or `luasocket.t`'s neighbor): `ace.reboot` and `ace.halt` are
  functions (not called).
- `wm.t`: `wm -s` starts and `wm list` works (the Start menu itself needs a
  mouse; by hand).

By hand (list in the commit and STATUS "Ask Andre"):
- The Ace icon and Start menu; launching wmdemo from `[Demos]`; a program
  whose path doesn't exist (dialog); editing `/sd/etc/start.menu` and seeing
  it at the next open; About; kshell from the menu; Quit GUI with a
  launched program running (confirm, the program ends); Restart and Turn
  off (confirm, then the message); the clock turning over a minute; the
  Wi-Fi icon going red with `wifi off` and back with `wifi on`; both info
  drop-downs; F10 and Left/Right across Ace, titles, Wi-Fi, clock.

## Open questions (provisional choices; record them in OPEN_QUESTIONS.md)

- Command lines: split on spaces with no quoting; the first word must be an
  absolute path.
- "Clock not set" means before 2026-01-01.
- Wi-Fi polled every 2 s.
- About's free memory (only if a call exists).
- `ace_halt` idles with everything powered (no deep sleep); a soft power
  switch is a Track B matter.
- One WM dialog at a time; a second request is ignored.
