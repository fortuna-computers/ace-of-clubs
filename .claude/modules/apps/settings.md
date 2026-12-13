# Settings app (`/sys/settings`, task 9.4f)

The system's settings in one window: a list of pages on the left, the selected page on the right, Apply / Revert / Restore defaults under it. C on `sdk/ui`. In the Start menu (`Settings = /sys/settings`, after Terminal). Decisions are DECISIONS "Settings app (9.4f)" (Andre, 2026-12-08).

## Code map

- `programs/settings/settings.c`: `main`, the fixed 480x336 window, the page list, the buttons, Apply / Revert / Restore, the unsaved-edit prompt; the page table (`pages[]`: data, a page is a row).
- `programs/settings/settings.h`: the page interface (`settings_page`: name, model, build, load, check, applied, shown, hidden) and what pages call (`settings_edited`, `settings_say`, `settings_theme_reload`, `settings_config_ops`).
- `programs/settings/settings_model.[ch]`: plain C, host-tested: a page's keys with loaded and pending values (set or not set); dirty, apply (changed keys only, in order, remembers the old values in `prev`), revert, restore. Config calls through `sm_ops`.
- `programs/settings/settings_theme.[ch]`: plain C, host-tested: the Appearance keys table (`st_keys`), color validation, theme file parser, theme names and the merged list of `/sys/etc/themes` and `/sd/etc/themes`.
- `programs/settings/settings_widgets.[ch]`: color/number drop-downs, the swatch and the desktop preview widgets.
- `programs/settings/settings_text.[ch]`: plain C, host-tested: UTC offset parse/format/list/shift, date and time field checks, hostname and NTP server checks, clock-format kind, size and storage-row text, NTP status text.
- `programs/settings/page_background.c`, `page_appearance.c`, `page_datetime.c`, `page_system.c`: the pages.
- `programs/settings/test/test_settings.c`: host tests (in `make test`), including a check that `classic.conf` equals `system.conf`'s defaults.
- `programs/etc/themes/{classic,dark,high-contrast}.conf`: the built-in themes (`rom.cmake`: `etc/themes` is a ROM subdirectory, so `/sys/etc/themes/*.conf`).
- `test/board/settings.t`: board smoke test.

## Behavior

- Each page owns a list of config keys (its model). Widgets edit the pending values; **Apply** writes the changed keys to `/sd/etc/system.conf` (`ace_config_set`/`unset`) and runs the page's `applied` (Background, Appearance: `wm_theme_reload`). **Revert** reloads the page; both are disabled while the page has no edits. **Restore defaults** (Yes/No): `ace_config_unset` of every key of the page, reload, `applied`.
- Leaving a page (another page, or the close box) with edits asks Yes (apply) / No (discard) / Cancel (stay, the list selection goes back). A failing Apply (no SD card: "Can't save wm.bar: no SD card") applies nothing and stays.
- **Background**: `wm.desktop`, `wm.desktop_pattern` (none/dots/checker radios), `wm.desktop_pattern_color` (disabled with none), a preview as the WM paints (dots: one pixel every 4, rows offset; checker: diagonals drawn as lines).
- **Appearance**: theme drop-down ("Custom" when the colors match no theme) and the roles list (21 keys: the `[wm]` colors except the desktop's and `clock_format`, the `[ui]` colors, `wm.font`); the selected role is edited with a drop-down (0-15, `none` for bevel and shadow only; 0-4 for the font) and a swatch. Picking a theme sets the keys it names (not applied until Apply).
- Theme files: INI with `[wm]`/`[ui]`; a key left out keeps the current value; desktop keys and `clock_format` in a theme are ignored; a bad value drops that key only. A user file replaces a built-in one of the same name.
- **Date & time**: *Set clock* (date and time fields, filled when the page is shown; `clock_settime`, acts at once), UTC offset drop-down (`clock.utc_offset`: "Not set", the real-world offsets, an extra item for a file value not in the list; applying a changed offset shifts the system clock by the difference, not from or to "Not set"), NTP check box, server field, *Sync now* (`ace_ntp_sync`) and a status label refreshed by a 1 s `ui_timer` while the page is shown, bar clock radios (24-hour, 12-hour, "Custom (...)" when the file holds another format). After an Apply that wrote the offset or an `ntp.*` key, with NTP on, `ace_ntp_sync()`; Apply and Restore also `wm_theme_reload` (the bar clock format).
- **System**: hostname field (`wifi.hostname`, "Applies at the next boot"), storage list from `ace_fs_mounts` and *Eject SD* (`ace_fs_eject(false)`, on EBUSY "N files are open on the SD card; close them first") and *Mount SD*, refreshed when the page is shown and after each; not part of Apply. Restore defaults unsets the hostname only.
- Outside the WM: message on stderr, exit 1; any argument: usage, exit 2.

## Decisions

- **2026-12-13, Settings app 9.4f-a as built.** Plan followed (`settings-appearance.md`, developed and deleted). Window 480x336, fixed. Pages are rows of a table in `settings.c`; a page's model is filled in its `build` (the Appearance keys come from `st_keys`), so `main` builds a page before `sm_load`. The unsaved-edit prompt is Yes/No/Cancel ("Apply your changes? (No throws them away.)"), the message box having no custom labels. `/sys/etc/themes` needed `rom.cmake` to accept a second-level ROM subdirectory (`rom_subdirs` now holds `etc/themes`).
- **2026-12-13, Settings app 9.4f-b as built.** Plan followed (`settings-system.md`, developed and deleted). Time field without seconds is rejected; the NTP status line is "Set the UTC offset first" (29 characters fit). The model keeps `written` and `prev` per key so the Date & time page can compute the offset shift after Apply. The mount list refreshes only on show and after Eject/Mount (not on a timer): a card swapped while the page is open shows after leaving and returning.

## Open

- No daylight-saving support (the clock module's own limit); no bar clock with seconds (not checked whether the bar redraws more than once a minute).
- The offset shift and a running NTP sync can race (NTP wins at its next sync; harmless).
- One copy at a time isn't enforced (a plain `start.menu` entry).
- Themes don't carry the background.
- Color picking is a numbered drop-down plus a swatch, not a grid.
- The look of Dark and High-contrast: Andre judges them on the board.
