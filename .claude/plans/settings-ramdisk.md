# Plan: Settings, RAM drive page (task 9.4h)

## Goal

A seventh page in Settings, **RAM drive**: the startup setting `fs.tmp_size`
(create at startup, size; saved with Apply, applies at the next boot) and buttons that act
on `/tmp` at once (Create now, Delete now), with a status line.

## Decisions

The decisions are in `modules/apps/settings.md`, Decisions "RAM drive page (9.4h)". What the code
needs beyond that entry:

- Size list (drop-down items, in order): `64K`, `128K`, `256K`, `512K`, `1M`, `2M`, `3M`, `4M`.
  The item text is the config value written (`ui_dropdown` item text = value). A file value
  that `size_parse` reads but is not in the list shows as an extra last item
  `Custom (<value>)` and writes back `<value>` unchanged (same idea as the Date & time page's
  UTC offset extra item: `page_datetime.c`). A file value `size_parse` rejects, or one out of
  64K..4M: the extra item as well, and `check` refuses Apply with
  "The size is from 64K to 4M." only while that item is selected and the box is checked.
- Key: one model key, `{ .section = "fs", .key = "tmp_size" }`. Check box off: pending value `"0"`.
  On: the selected item's value. Loading: value `""` or `"0"` -> box off, drop-down on `1M`
  (the default) but disabled; unset key -> `sm_get` returns NULL -> box on, `1M`.
  (Defaults: `programs/etc/system.conf:23` holds `tmp_size = 1M`; `programs/init/init.c:126-145`
  treats `""` and `"0"` as "no drive".)
- Status line: from `ace_fs_mounts`, the entry whose `path` is `/tmp`:
  `/tmp: 1024 KB, 1003 KB free` (the `ramdisk` program's wording: `doc/user/apps/shell/ramdisk.md`),
  else `No RAM drive`. Use KB like `ramdisk` (not `stx_size`), so the two agree.
- Timer: 2000 ms while shown, `ui_timer`/`ui_timer_cancel` in `shown`/`hidden`, as
  `page_processes.c:24,110-117`.
- Create now: size = the drop-down's selected value through `size_parse` (pending, even when not
  applied; enabled even when the box is unchecked). Errors: ENOMEM "Can't create the RAM drive:
  not enough free memory.", EINVAL "Can't create the RAM drive: the size is from 64K to 4M.",
  else "Can't create the RAM drive: <strerror>." (`UI_MB_ERROR`). Enabled only with no drive.
- Delete now: enabled only with a drive. Yes/No (`UI_MB_YES_NO | UI_MB_WARNING | UI_MB_DEFAULT2`):
  "Delete the RAM drive? Every file on /tmp is lost." Then `ace_fs_ram_delete(false)`; on EBUSY
  a second Yes/No: "Files are open on /tmp. Close them and delete anyway? The programs that hold
  them get errors." Yes -> `ace_fs_ram_delete(true)`. (No count in the text: `ace_fs_open_files()`
  counts every volume's files, not `/tmp`'s; see `doc/developer/ace/ace-fs.md#ace_fs_open_files`.)
  Other errors: "Can't delete the RAM drive: <strerror>."
- Message boxes: `ui_message_box_run(settings_window(), "Settings", ...)` as `page_processes.c:139`;
  `settings_say` for errors.

## Steps

1. `settings_text.[ch]`: add, plain C, no ui calls:
   - `extern const char *const stx_tmp_sizes[]; enum { STX_TMP_SIZES = 8 };`
   - `int stx_tmp_size_index(const char *value)`: index in the list, or -1 (exact text match,
     case as written: `1m` is not in the list -> -1, shows as Custom).
   - `bool stx_tmp_size_ok(const char *value)`: `size_parse` succeeds and 65536 <= bytes <= 4194304.
   - `void stx_tmp_status(const ace_mount_t *m, int n, char *out, size_t size)`: the status line.
2. `page_ramdisk.c` (new, ~180 lines): model, widgets (layout below), `load`, `check`,
   `shown`/`hidden` (timer, refresh), `on_box`, `on_size`, `on_create`, `on_delete`, `refresh`
   (status text and button enables). `settings_page page_ramdisk = { .name = "RAM drive", ... }`.
3. `settings.h`: declare `page_ramdisk`. `settings.c:23`: insert `&page_ramdisk` after
   `&page_system`.
4. Build: `kernel/main/rom.cmake:101` `program_sources_settings` gets `${ACE_UTIL_SIZE}`; check
   `programs/wm/settings` source listing picks up `page_ramdisk.c` (glob or list: look where
   `page_services.c` is named, if anywhere). `test/host.mk:549-551`: add `../sdk/util/size_util.c`
   to `test_settings_SRC` and `-I ../sdk/util` to the flags.
5. Host tests in `test/test_settings.c` (below). `make test`.
6. Board: build, flash, run `settings.t` (`BOARD_TEST_ARGS="settings"`). Open the page by hand
   once if the board is free, else leave it to the hand check.
7. Docs and notes (same commit):
   - `doc/user/apps/gui/settings.md`: the page in "The pages" list (after System) and a
     "### RAM drive" section (the check box, size, "applies at the next boot", Create now /
     Delete now and their questions, resize = delete then create, the status line; Restore
     defaults = 1M at startup). A screenshot is not needed now.
   - `doc/user/configuration.md:43` (`fs.tmp_size` row) and `doc/user/apps/shell/ramdisk.md`
     ("To change the size..." line, See also): point to the Settings page.
   - `.claude/modules/apps/settings.md`: Code map (`page_ramdisk.c`; `settings_text` gains the
     RAM drive helpers), Behavior bullet pointing to the doc section.
   - `.claude/COVERAGE.md` "Checks by hand": the RAM drive page (toggle + Apply + reboot, Create
     now with a pending size, Delete now with a file open in `vi /tmp/x`: the force question).
   - `TASKS.md`: 9.4h to Part 2 as done; delete this plan file.

## Layout (box is the page area, as `page_system.c:build`)

- Group "At startup" (y 0, height ~92): check box "Create at startup" (8,18); label "Size:" and
  drop-down (8,46 / 60,44, width 120); label "Applies at the next boot" (8,70).
- Group "Now" (y ~100, height ~86): status label (8,18, full width); buttons "Create now"
  (8,46,100,24) and "Delete now" (116,46,100,24).

## Tests (host, `test_settings`)

- `stx_tmp_size_index`: each of the 8 items -> its index; `"1536K"`, `"1m"`, `""`, `"0"` -> -1
  (callers never pass NULL).
- `stx_tmp_size_ok`: `64K`, `4M`, `65536`, `1536K` true; `32K`, `5M`, `4097K`, `abc`, `""`, `1G` false.
- `stx_tmp_status`: list with `/sys`, `/sd`, `/tmp` (size 1048576, free 1027072) ->
  `/tmp: 1024 KB, 1003 KB free`; without `/tmp` -> `No RAM drive`; n = 0 -> `No RAM drive`.
- `classic.conf` / `system.conf` check is unaffected (no theme key).

Board: none new (the battery cannot drive the window); `settings.t` must still pass.

## Open

- No resize button (delete then create); no count of `/tmp`'s own open files (the kernel has
  only the global count).
