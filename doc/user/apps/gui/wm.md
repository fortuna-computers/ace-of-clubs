# The desktop (window manager)

![screenshot: the desktop: the menu bar with the focused program's File and Edit menus, the Windows and Wi-Fi icons and the clock, a demo window and a terminal over it](img/wm.png)

## What it does

The window manager (`wm`) draws the desktop on the monitor: the menu bar, the
Start menu, and the windows of GUI programs. `init` starts it at boot
(`init.session = wm`); from the shell, `wm &` starts it by hand.

- **The menu bar** at the top. At the left, the Ace of Clubs card opens the
  **Start menu**, then the menus of the focused program. At the right: the
  the desktop numbers **1** to **4** (the current desktop highlighted; a
  click switches to it), the **Windows** menu, the **Wi-Fi** menu, the
  **volume** icon and the clock.
- **The system monitor** is a panel at the desktop's top right, under all
  the windows (a window covers it; it shows on every desktop). In a small font
  it shows two charts of the last two minutes, one sample a second: the CPU
  load (both cores together) and the PSRAM in use, each with its percent and,
  for the PSRAM, the free amount; between them the internal RAM as text only
  (percent and free amount); then the chip's
  temperature (the die sensor: about 2 degrees off the room's), the uptime
  (`Up 42 s`, `Up 3 min`, `Up 2 h 05 min`, `Up 3 d 4 h`), the hostname,
  the IP address and the public address (`Public -` until it is known; see below) or
  `Disconnected`, and the SD card's use as a bar with `used / size` (looked at
  every 30 seconds; `No SD card` without one) and, when the RAM drive `/tmp`
  exists, a line `Tmp used / size`. Turn it off with
  `wm.show_monitor = no` and its colors with `wm.monitor` and `wm.monitor_back`
  ([Configuration](../../configuration.md)), then `wm reload`.

  The public address comes from an outside server: while Wi-Fi is connected
  the WM sends a plain HTTP request (`GET /` to `wm.public_ip_url`, by default
  `http://api.ipify.org/`) right after connecting, every 10 minutes, and again
  after a minute when it failed. The panel therefore sends traffic to that
  server and shows what it answers when it is a dotted address. A failure is
  logged once on the WM's standard error. Set `wm.public_ip_url` empty to turn
  the lookup off; only `http://host[:port]/path` is accepted (no HTTPS).

  ![screenshot: the desktop with the system monitor panel at the top right](img/wm-monitor.png)
- **The Start menu** lists About Ace of Clubs (the name, the version and
  build from `uname()`, the owner, the project's GitHub address, and a picture
  of the Ace of Clubs card; the card art is "01 of clubs A" by David Bellot, LGPL 2.1 or later,
  [Wikimedia Commons](https://commons.wikimedia.org/wiki/File:01_of_clubs_A.svg)),
  the programs of
  `start.menu` ([Configuration](../../configuration.md): Terminal at the top, then
  Accessories, Internet, Programming, Games, Emulators, Settings, Help), **Quit GUI** (when `wm` was not started by `init`),
  **Restart...** and **Turn off...**. (`kshell` is not in it: run it from a shell.)
- **Windows** have a frame with a title bar and three boxes: minimize,
  maximize and close. Drag the title bar to move a window, and the edges and
  corners to resize it. The close box asks the program to close the window;
  if the program does not answer, click it again a second later and the window
  manager ends the program (not when the program opened a dialog meanwhile,
  such as "Save changes?"). A click focuses and raises a window; keys go to the
  focused window. A maximized window has no frame: it fills the screen below
  the bar, and while it has the focus the bar's right side, right of the
  clock, shows its three buttons (minimize, restore, close).

## How to use it

- **Minimize** hides the window; the Windows menu brings it back (minimized
  windows are shown in brackets).
- **Maximize** makes the window fill the screen below the bar, with no frame
  and no title bar; it cannot be moved or resized meanwhile. A double-click on
  the title bar does the same (not for fixed-size windows and dialogs). The
  menu bar then acts as the title bar: its right end has the minimize,
  restore and close buttons of the focused maximized window (they go when
  another window or the desktop has the focus), and a double-click on an empty
  part of the bar restores the window. The bar takes the focused title bar's
  colours while it stands in for the title bar.
- **Desktops**: there are four virtual desktops. **Alt+1** to **Alt+4**
  switch to one; **Alt+Shift+1** to **Alt+Shift+4** move the focused window
  (with its dialogs) to another desktop. A window stays on the desktop it
  was opened on; the programs are not told. Each desktop keeps its own
  windows, minimized state and focus. Choosing a window of another desktop
  (Alt+Tab is limited to this desktop; the Start menu opening a program that
  already runs elsewhere) switches to it. Open drop-downs and menus close
  when you switch. The **Windows** menu lists the windows by desktop, under
  a "Desktop N" heading each (most recently used first inside a group), and
  ends with **Move to desktop**, a submenu that moves the focused window
  (greyed when no window has the focus; its own desktop is greyed).
- **Alt+Tab** shows a box listing this desktop's windows, most recently used first; keep
  Alt down and press Tab (or Down) to move down, Shift+Tab (or Up) to move up,
  and let go of Alt to switch. Esc cancels. Alt+Shift+Tab starts at the last
  window.
- **Wi-Fi menu**: the status and **Configure...**, which opens the
  [Wi-Fi window](wificonf.md).
- **Volume**: the speaker icon shows the master volume with 0 to 3 waves
  (a red cross at volume 0 or when there is no audio, headphones when the
  speaker is off; it follows `volume` commands within 2 seconds). Click it
  to open a slider and a **Speaker** line. Click or drag on the slider to set
  the volume (a beep plays on release, none at 0); click Speaker to switch
  the speaker on or off (the headphones play only with the speaker off). Keys, after F10 or a
  click: Left/Down and Right/Up change the volume by 5, Home sets 0, End 100,
  Space or Enter switch the speaker, Esc closes it. Without audio it only
  says "No audio". See [volume](../shell/volume.md).
- **Clock**: click it to open a calendar of the current month, today
  marked, with the full date and the time (ticking) below. `<` and `>` (or
  Left and Right) step one month, **Today** (or Home) comes back to the
  current month, Esc closes it. Weeks start on Sunday; years 1900 to 2099.
  When the clock is not set it only says so.
- **Clipboard**: text widgets support copy, cut and paste; the clipboard is
  shared by all programs.

### Idle and the screen saver

After `wm.screensaver_minutes` of no key or mouse input the window manager runs
the program named by `wm.screensaver` (see [Screen savers](screensaver.md)); the
first input ends it and brings the desktop back.

### The `wm` command

```
wm [-v] [-s]      run the window manager (-v logs every message)
wm list           the clients and windows
wm reload         reread the theme
wm clip           print the clipboard
wm clip set [WORDS...]   set it (or from standard input)
wm clip clear     empty it
```

`wm reload` and the others fail with a message when no window manager is
running. The look comes from the `wm.*` settings: see
[Configuration](../../configuration.md).

### Oddities

- When you leave [kshell](../../kshell.md), the windows are redrawn by their programs.
- A full-screen game has the whole screen and the keyboard: the window
  manager's keys (Ctrl+Alt+Backspace, Alt+Tab) don't work until it goes back to
  a window or ends. If it hangs, stop it from the shell on the UART (`kill`);
  the desktop comes back.
- Occasionally the card stops sending window events after a window is moved to
  exactly the right edge of the screen (a known problem on the card's side).

## Keys

| Key | Action |
|---|---|
| Alt+Tab, Alt+Shift+Tab | the window switcher |
| Alt+1..4 | switch to desktop 1-4 |
| Alt+Shift+1..4 | move the focused window to desktop 1-4 |
| F10 | open the menus |
| Ctrl+Alt+W | disconnect the program that owns the focused window |
| Ctrl+Alt+Backspace | quit the window manager |
| Ctrl+F12 | the graphics card's own setup menu (monitor aspect, keyboard layout); the desktop follows the aspect: 848x480 on a 16:9 monitor, 640x480 on a 4:3 one; windows past the new right edge are moved in, maximized ones refit |
