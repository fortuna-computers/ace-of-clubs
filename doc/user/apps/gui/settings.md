# Settings

![screenshot: the Settings window on the Background page](img/settings.png)

## What it does

The place to change how the computer looks and behaves. Open it from the Start
menu.

One window with a list of pages on the left and the selected page on the
right. Under the page are three buttons: **Apply**, **Revert** and **Restore
defaults**. Changes stay in the window until you press **Apply**, which saves
them to `/sd/etc/system.conf` (see [Configuration](../../configuration.md)) and
applies them: the desktop and every open window repaint at once.

The pages:

- **Background**: the desktop's color, its pattern (none, dots or checker) and
  the pattern's color, with a preview.
- **Appearance**: a **theme** and every color of the menu bar, menus, title
  bars and windows, plus the font of the menu bar and title bars, and the colors of the system
  monitor panel on the desktop.
- **Screen saver**: which [screen saver](screensaver.md) starts when the computer is idle, and after how long.
- **Date & time**: set the clock by hand, the UTC offset, network time (NTP)
  and the format of the clock in the menu bar.
- **System**: the hostname and the SD card.
- **RAM drive**: whether `/tmp` is created at startup and its size, and buttons to create or delete it now.
- **Processes**: the memory and the running programs, and a way to end one.
- **Memory**: where the computer's RAM and flash go, as four bars.
- **Services**: the services init keeps running, with Start, Stop and Restart, and whether each starts at boot.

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

### Date & time

- **Set clock** sets the clock to the date (`YYYY-MM-DD`, 2000 to 2099) and
  time (`HH:MM:SS`) in the two fields, at once (no Apply needed). The fields
  show the current time when the page opens. The clock chip keeps the time
  across reboots. With NTP on, the next sync corrects what you set.
- **UTC offset** is the distance of your local time from UTC, from -12:00 to
  +14:00. **Not set** (the default) means UTC. The clock holds UTC, so applying a
  new offset changes only the zone the clock shows, not the moment. The time
  typed in the two fields above is local. There is no daylight saving: change
  the offset twice a year.
- **Use NTP** and **Server** choose whether and where the time comes from.
  **Sync now** asks the server at once. The line under it shows the state
  (updated every second), and the last error, if any. After an Apply that
  changes the offset or an NTP setting, a sync starts.
- **Menu bar clock**: 24-hour or 12-hour. A format set by hand in
  `system.conf` shows as a third choice, **Custom**.

### System

![screenshot: the System page](img/settings-system.png)

- **Hostname** is the name the computer gives the router. It changes at the
  next boot. It has 1 to 32 letters, digits or `-`, and doesn't start or end
  with `-`.
- **Storage** lists the mounted volumes with their size and free space.
  **Eject SD** unmounts the card so you can remove it; if programs have files
  open on it, it says how many and does nothing. **Mount SD** mounts a card
  that was inserted or ejected. Both act at once. After an eject there is no
  `/sd/etc/system.conf`, so Apply on any page says it can't save.

### RAM drive

- **Create at startup** and **Size** (64K to 4M) set `fs.tmp_size`, the RAM drive `/tmp` that
  `init` creates at boot. They are saved with **Apply** and take effect at the next boot. Unchecked
  saves `0` (no drive); **Restore defaults** goes back to 1M at startup. A size in the file that is
  not in the list shows as an extra item, **Custom (...)**, and Apply refuses a custom size outside
  64K to 4M.
- The status line shows the drive now, like `ramdisk` ("/tmp: 1024 KB, 1003 KB free", or "No RAM
  drive"), and refreshes every 2 seconds.
- **Create now** makes the drive with the size shown in the list, whether it is applied or not
  (enabled only with no drive). **Delete now** asks first, since every file on `/tmp` is lost; if
  programs have files open on it, a second question offers to delete anyway (they get errors).
  Both act at once and are not part of Apply. To resize the drive, delete it and create it again.

### Screen saver

- **Screen saver** lists **None** and the programs in `/sys/scrsavers` and `/sd/scrsavers`, merged
  and sorted, with the first letter capitalized (`starfield` shows as Starfield). It sets
  `wm.screensaver` (the file name; None writes `none`). A file name that is in neither folder shows
  as **Missing (name)** and the window manager logs it when it tries to start it.
- **Start after** (1, 2, 3, 5, 10, 15, 20, 30 or 60 minutes) sets `wm.screensaver_minutes`. A value in
  the file that is not in the list shows as **Custom (N minutes)**. It is disabled with None.
- **Preview** runs the chosen saver now, applied or not (disabled with None). Any key or mouse
  action after its first half second ends it.
- Both keys are saved with **Apply**, and the window manager reads them at once. **Restore defaults**
  unsets both (Starfield after 10 minutes).

### Processes

This page has nothing to apply: **Apply**, **Revert** and **Restore defaults**
are disabled while it is shown. It refreshes itself every 2 seconds.

- **Memory** has one bar for each of the computer's two memories, **Internal
  RAM** (fast, small, shared with the system) and **PSRAM** (where programs
  and their data live). The bar is how much is in use; the text under it says
  how much is free, and the **largest** free block, the biggest
  single piece a program could still get.
- The list has one row for each process: its number (**PID**), **NAME**, the
  memory it holds in PSRAM and in internal RAM (`K`, `M`: kilobytes,
  megabytes), the number of threads (**TH**) and its **STATE**: `run`,
  `exited` or `killed` (ended, and not yet collected by its parent).
- **Kill** ends the selected process at once. It asks first ("End process 12
  (term)? Its unsaved work is lost."), and says more for `wm` (every window
  closes, Settings too) and for Settings itself. It is disabled when nothing is
  selected, for `init` (process 1, which can't be ended) and for ended
  processes.

### Memory

Like Processes, this page has nothing to apply, and it refreshes every 2
seconds. It shows four bars, in the style of the graphics card's RAM map
(Ctrl+Shift+F12). Each bar is piled by use, not by address, and has a title (its
size, and for the two heaps how much is free and the **largest** free block), a
**legend** with the size of each part, and a color for each used part. Free
memory is black. The parts come from `ace_mem_parts`
([ace-mem](../../../developer/ace/ace-mem.md)).

- **SRAM** (the chip's 512 KB): System (code, static data and caches), Kernel,
  Programs, Stacks, Fragmentation and Free.
- **PSRAM** (8 MB, by use): Programs, Stacks, RAM drive, Kernel,
  Fragmentation and Free.
- **PSRAM by process**: the same memory by who holds it: the biggest running
  programs by name (a name two programs share shows as `name (pid)`), **Others**
  when more than four run, **Not programs** (the kernel, stacks, the RAM drive
  and fragmentation) and Free.
- **Flash** (16 MB), in address order: Boot, Settings, Firmware, the room left
  for the firmware, the ROM disk and the room left in it.

**Fragmentation** (drawn as white dots) is free memory in holes under 4 KB: it
counts as free, but no program can get a larger block from it.

### Services

The list shows each service init knows (**NAME**, **STATE**: `stopped`, `running`,
`waiting` or `failed`, **PID**, and **BOOT**: `yes` when it starts at boot). It
refreshes every 2 seconds. If init does not answer, the page says so under the list.

- **Start**, **Stop** and **Restart** act at once on the selected service, like the
  `service` command (`doc/user/apps/shell/service.md`). Start is enabled when the
  service is not running, Stop when it is running or waiting to restart, Restart when
  it is running. A failure is shown in a message box.
- **Start at boot** edits the `init.services` list for the selected service. Like
  other pages it is saved with **Apply** (and **Revert** drops it); it takes effect at
  the next boot. **Restore defaults** clears the list.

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
