# Settings app (`/sys/wm/settings`, task 9.4f)

The system's settings in one window: a list of pages on the left, the selected page on the right, Apply / Revert / Restore defaults under it. C on `sdk/ui`. In the Start menu (`Settings = /sys/wm/settings`, after Terminal). Decisions are DECISIONS "Settings app (9.4f)" (Andre, 2026-12-08).

## Code map

- `programs/wm/settings/settings.c`: `main`, the fixed 480x336 window, the page list, the buttons, Apply / Revert / Restore, the unsaved-edit prompt; the page table (`pages[]`: data, a page is a row).
- `programs/wm/settings/settings.h`: the page interface (`settings_page`: name, model, build, load, check, applied, shown, hidden) and what pages call (`settings_edited`, `settings_say`, `settings_theme_reload`, `settings_config_ops`).
- `programs/wm/settings/settings_model.[ch]`: plain C, host-tested: a page's keys with loaded and pending values (set or not set); dirty, apply (changed keys only, in order, remembers the old values in `prev`), revert, restore. Config calls through `sm_ops`.
- `programs/wm/settings/settings_theme.[ch]`: plain C, host-tested: the Appearance keys table (`st_keys`), color validation, theme file parser, theme names and the merged list of `/sys/etc/themes` and `/sd/etc/themes`.
- `programs/wm/settings/settings_widgets.[ch]`: the font-number drop-down, color string helpers (the color drop-down and swatch are `sdk/ui`'s) and the desktop preview widget.
- `programs/wm/settings/settings_text.[ch]`: plain C, host-tested: UTC offset parse/format/list/shift, date and time field checks, hostname and NTP server checks, clock-format kind, size and storage-row text, NTP status text, the Processes page's heap text, and the Services page's row, boot-list word helpers and error text, row/header, killable check and kill question.
- `programs/wm/settings/page_background.c`, `page_appearance.c`, `page_datetime.c`, `page_system.c`, `page_ramdisk.c`, `page_processes.c`, `page_services.c`: the pages (Processes: no keys, a 2 s timer while shown, kill with a confirm; Services: key `init.services`, a 2 s timer, `service_*` calls, boot check box edits the pending list).
- `programs/wm/settings/test/test_settings.c`: host tests (in `make test`), including a check that `classic.conf` equals `system.conf`'s defaults.
- `programs/etc/themes/{classic,dark,high-contrast}.conf`: the built-in themes (`rom.cmake`: `etc/themes` is a ROM subdirectory, so `/sys/etc/themes/*.conf`).
- `test/board/settings.t`: board smoke test.

## Behavior

- Each page owns a list of config keys (its model). Widgets edit the pending values; **Apply** writes the changed keys to `/sd/etc/system.conf` (`ace_config_set`/`unset`) and runs the page's `applied` (Background, Appearance: `wm_theme_reload`). **Revert** reloads the page; both are disabled while the page has no edits. **Restore defaults** (Yes/No): `ace_config_unset` of every key of the page, reload, `applied`.
- Leaving a page (another page, or the close box) with edits asks Yes (apply) / No (discard) / Cancel (stay, the list selection goes back). A failing Apply (no SD card: "Can't save wm.bar: no SD card") applies nothing and stays.
- **Background**: `wm.desktop`, `wm.desktop_pattern` (none/dots/checker radios), `wm.desktop_pattern_color` (disabled with none), a preview as the WM paints (dots: one pixel every 4, rows offset; checker: diagonals drawn as lines).
- **Appearance**: theme drop-down ("Custom" when the colors match no theme) and the roles list (21 keys: the `[wm]` colors except the desktop's and `clock_format`, the `[ui]` colors, `wm.font`); the selected role is edited with a drop-down (0-15, `none` for bevel and shadow only; 0-4 for the font) and a swatch. Picking a theme sets the keys it names (not applied until Apply).
- **Processes**: see `doc/user/apps/gui/settings.md`. A page with an empty model disables Apply, Revert and Restore defaults (`update_buttons`).
- Theme files: INI with `[wm]`/`[ui]`; a key left out keeps the current value; desktop keys and `clock_format` in a theme are ignored; a bad value drops that key only. A user file replaces a built-in one of the same name.
- **Date & time**: *Set clock* (date and time fields, filled when the page is shown; `clock_settime`, acts at once), UTC offset drop-down (`clock.utc_offset`: "Not set", the real-world offsets, an extra item for a file value not in the list; applying a changed offset shifts the system clock by the difference, not from or to "Not set"), NTP check box, server field, *Sync now* (`ace_ntp_sync`) and a status label refreshed by a 1 s `ui_timer` while the page is shown, bar clock radios (24-hour, 12-hour, "Custom (...)" when the file holds another format). After an Apply that wrote the offset or an `ntp.*` key, with NTP on, `ace_ntp_sync()`; Apply and Restore also `wm_theme_reload` (the bar clock format).
- **RAM drive**: see `doc/user/apps/gui/settings.md`; `settings_text` has `stx_tmp_sizes`, `stx_tmp_size_index`, `stx_tmp_size_ok`, `stx_tmp_status`.
- **System**: hostname field (`wifi.hostname`, "Applies at the next boot"), storage list from `ace_fs_mounts` and *Eject SD* (`ace_fs_eject(false)`, on EBUSY "N files are open on the SD card; close them first") and *Mount SD*, refreshed when the page is shown and after each; not part of Apply. Restore defaults unsets the hostname only.
- Outside the WM: message on stderr, exit 1; any argument: usage, exit 2.

## Decisions

- **2026-12-13, Settings app 9.4f-a as built.** Plan followed (`settings-appearance.md`, developed and deleted). Window 480x336, fixed. Pages are rows of a table in `settings.c`; a page's model is filled in its `build` (the Appearance keys come from `st_keys`), so `main` builds a page before `sm_load`. The unsaved-edit prompt is Yes/No/Cancel ("Apply your changes? (No throws them away.)"), the message box having no custom labels. `/sys/etc/themes` needed `rom.cmake` to accept a second-level ROM subdirectory (`rom_subdirs` now holds `etc/themes`).
- **2026-12-13, Settings app 9.4f-b as built.** Plan followed (`settings-system.md`, developed and deleted). Time field without seconds is rejected; the NTP status line is "Set the UTC offset first" (29 characters fit). The model keeps `written` and `prev` per key so the Date & time page can compute the offset shift after Apply. The mount list refreshes only on show and after Eject/Mount (not on a timer): a card swapped while the page is open shows after leaving and returning.
- **2026-12-13, Processes page and ace_mem_info (9.4g).** (Andre.) Settings gets a fifth page, **Processes**, last in the list: system memory and the process list, with a Kill button. Why its own page: the System page is full (hostname, storage) and a process list needs the room; a separate task-manager app was not wanted.
  - Memory: a "Memory" group, one row per heap (internal RAM, PSRAM): a progress bar of used/total and a label "120 KB free, largest 96 KB". The lowest free since boot is in the call and in Lua, not on the page (a debugging number).
  - Processes: a list of fixed-width text rows (PID, name, PSRAM, fast RAM, threads, state; the font is fixed-width), refreshed every 2 s while the page is shown (timer cancelled when hidden); the selection follows its pid across refreshes.
  - Kill: any process but init (the kernel refuses pid 1), `kill(pid, SIGKILL)` (exit 137), always after a Yes/No box naming it ("End process 12 (term)? Its unsaved work is lost."), with an extra sentence for `wm` ("Every window closes, this one too.") and for Settings itself ("This closes Settings."). Disabled with no selection, for pid 1 and for ended rows. Why a confirm and no protected list: `kill()` ends a process at once (no signal handlers), but Andre wants to be able to end anything.
  - A page with no keys (empty model) disables Apply, Revert and Restore defaults.
  - Kernel interface: a new header `<ace/mem.h>` with `int ace_mem_info(ace_mem_info_t *out)`, the struct holding two `ace_heap_info_t` (`internal`, `psram`: total, free, largest free block, min free since boot); Lua `ace.mem_info()`. Why: no call let a program read free memory (only kshell's `heap`); memory is its own area, not a process call; per-process use already comes from `ace_proc_list`. Layers: `mem_heap_info` in the mem module (`mem_raw_esp.c`, the same heap capabilities programs allocate with), `proc_ace_mem_info` copies it into the ABI type.
  - Split: 9.4g1 the call (`plans/mem-info.md`), 9.4g2 the page (`plans/settings-processes.md`).
- **2026-12-17, RAM drive page (9.4h).** (Andre.) A seventh page, **RAM drive**, after System (full). Group "At startup": a *Create at startup* check box and a size drop-down (64K-4M presets, a file value not in the list as "Custom (...)"), key `fs.tmp_size`, saved with Apply, applies at the next boot; unchecked writes `0` (unset means the 1M default); Restore defaults unsets it. Group "Now": a status line (refreshed on show, after the buttons and every 2 s), **Create now** (the drop-down's size, applied or not; enabled with no drive) and **Delete now** (Yes/No, then on EBUSY a second Yes/No that deletes with force). Resize = delete then create, no own button. Why live buttons too: changing the size should not need a reboot or a terminal, and the System page already mixes boot settings with act-now buttons. Plan `plans/settings-ramdisk.md`.

## Open

- No daylight-saving support (the clock module's own limit); no bar clock with seconds (not checked whether the bar redraws more than once a minute).
- The offset shift and a running NTP sync can race (NTP wins at its next sync; harmless).
- One copy at a time isn't enforced (a plain `start.menu` entry).
- Themes don't carry the background.
- Color picking is a numbered drop-down plus a swatch, not a grid. (9.3c1 moves both into the widget library, items "N Name": ui.md "Terminal settings (9.3c)".)
- No CPU use per process on the Processes page (kshell's `tasks` has it; not in the ABI).
- The look of Dark and High-contrast: Andre judges them on the board.
