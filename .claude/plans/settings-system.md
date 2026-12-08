# Plan: Settings app, Date & time + System pages (task 9.4f-b)

Needs 9.4f-a (`settings-appearance.md`: `/sys/settings`, the page mechanism,
`settings_model`, `.claude/modules/apps/settings.md`). Read that module file
first: it describes the page interface as built. Decisions: DECISIONS
"Settings app (9.4f)" (Andre, 2026-12-08).

## Goal

Two more pages in `/sys/settings`, after Appearance in the category list:
**Date & time** and **System**. Same Apply / Revert / Restore defaults and
unsaved-edit behavior as the other pages, plus a few buttons that act at once
(set the clock, sync, eject, mount).

## Decisions (Andre)

- **Date & time** page:
  - **Set the clock by hand**: a date field (`YYYY-MM-DD`) and a time field
    (`HH:MM:SS`), filled with the current local time when the page is shown,
    and a **Set clock** button that acts at once (not through Apply):
    `clock_settime(CLOCK_REALTIME)` (the kernel also writes the DS1307:
    `<ace/i2c.h>`). Year 2000-2099 (the DS1307's range). With NTP on, a note
    "NTP will correct it at the next sync".
  - **UTC offset**: a drop-down (`clock.utc_offset`). First item "Not set"
    (key unset; NTP then does nothing, as today), then the real-world offsets
    from -12:00 to +14:00: whole hours, the half hours in use (-09:30, -03:30,
    +03:30, +04:30, +05:30, +06:30, +09:30, +10:30) and +05:45, +08:45, +12:45.
    A value in the file that isn't in the list is shown as an extra item
    holding it. No daylight saving (as the clock module).
  - **Changing the offset shifts the clock now** (Andre): the system clock
    holds local time, so on Apply, going from offset A to offset B moves the
    clock by B - A (e.g. -03:00 -> +01:00: +4 h) with `clock_settime`. From or
    to "Not set": no shift (the old or new local time is unknown).
  - **NTP**: "Use NTP" check box (`ntp.enabled`), server field (`ntp.server`,
    not empty, no spaces), a **Sync now** button (`ace_ntp_sync`, acts at
    once) and a status label from `ace_ntp_status` (state, last sync, last
    error), refreshed by a 1 s `ui_timer` while the page is shown. After an
    Apply that changed any `ntp.*` key or the offset, call `ace_ntp_sync()`
    (it rereads the settings) when NTP is on.
  - **Bar clock**: radio 24-hour (`%H:%M`) / 12-hour (`%I:%M %p`)
    (`wm.clock_format`); any other value in the file shows a third radio
    "Custom (<value>)" that keeps it. Applying it calls `wm_theme_reload()`.
- **System** page:
  - **Hostname** field (`wifi.hostname`): 1-32 characters, letters, digits
    and `-`, not starting or ending with `-`; a note "Applies at the next
    boot" (the kernel reads it only in `net_init`).
  - **Storage** (live, not part of Apply): one row per volume from
    `ace_fs_mounts` (path, type, size and free, e.g. "/sd  FAT32  29.7 GB,
    12.1 GB free"; `/sys` shows size only, read-only), refreshed when the page
    is shown and after an eject/mount; **Eject SD** and **Mount SD** buttons
    (enabled by whether `/sd` is mounted and a card is present,
    `ace_sd_present`).
  - **Eject refuses when files are open** (Andre): `ace_fs_eject(false)`;
    on `EBUSY` show "N files are open on the SD card; close them first"
    (`ace_fs_open_files`) and do nothing. No force.
  - After an eject, `/sd/etc/system.conf` is gone: Apply on any page then
    fails with the model's error message (9.4f-a), which is right.
  - **Restore defaults** on this page unsets `wifi.hostname` only.
  - The boot session (`init.session`) is **not** on this page (Andre).

## Code layout (proposal)

- `programs/settings/page_datetime.c`, `page_system.c`: the pages, registered
  in the page table of `settings.c`.
- `programs/settings/settings_text.[ch]` (or extend an existing pure file
  from 9.4f-a): **plain C, host-tested**: offset parse/format and the
  offset list; offset difference in seconds; date and time field parsing and
  range checks; hostname check; clock-format <-> radio mapping; size
  formatting ("512 KB", "29.7 GB"); storage row text; NTP status text.
- Tests in `programs/settings/test/test_settings.c`.
- Update the Code map in `.claude/modules/apps/settings.md` with the new files
  and the pages' behavior (same commit).

## Steps

1. Pure helpers with host tests.
2. Date & time page.
3. System page.
4. Extend `test/board/settings.t`: the window still opens. Add what the
   board can check without clicking: nothing new needed beyond the smoke
   test, unless 9.4f-a added a way to select a page from the test.
5. Update the module file; delete this plan; commit with `Decisions:` /
   `Open questions:`. Board: `BOARD_TEST_ARGS="settings"`, host `make test`.

## Tests (host)

- Offsets: "+00:00", "-03:00", "+05:45", "+14:00", "-12:00" parse; "+14:30",
  "-12:30", "3:00", "+3:00", "+03:60", "" rejected; difference -03:00 ->
  +01:00 is +14400 s, +05:45 -> -09:30 is -54900 s; list order; a value not
  in the list gets its extra item.
- Date/time fields: "2026-12-08" and "23:59:59" accept; "2026-02-30",
  "2026-13-01", "1999-12-31", "2100-01-01", "24:00:00", "12:60:00", "12:00"
  (no seconds: provisional, reject), extra spaces trimmed; leap day
  2028-02-29 accepted, 2027-02-29 rejected.
- Hostname: "ace-of-clubs" ok; "", "-a", "a-", "a b", "a_b", 33 characters
  rejected; 32 ok.
- NTP server: empty and "a b" rejected.
- Clock format: `%H:%M` -> 24-hour, `%I:%M %p` -> 12-hour, `%H:%M:%S` ->
  custom with the value kept.
- Sizes: 0, 1023 B, 1 KB, 1.5 MB, 29.7 GB rounding; storage row for `/sys`
  (no free) and `/sd`.
- Apply with offset change: the model reports the old and new offset values
  so the page can compute the shift (fake config).

## By hand (Andre, on the board)

- Set the clock by hand; reboot; the time survived (DS1307).
- Offset -03:00 -> +01:00: the bar clock jumps +4 h at once; with Wi-Fi and
  NTP on, Sync now shows a sync.
- NTP off: the status says so; Sync now reports it.
- 12-hour clock in the bar.
- Hostname change, reboot, the router sees it.
- Eject with a `vi` open on `/sd` (refused with the count), then without
  (ejected; Mount brings it back; the list updates).

## Open (provisional; record in OPEN_QUESTIONS as built)

- Time field without seconds rejected.
- No daylight-saving support (the clock module's own limit).
- A bar clock with seconds isn't offered (the WM's bar may update only once
  a minute; check before adding).
- The offset shift and a running NTP sync can race (NTP wins at its next
  sync; harmless).
