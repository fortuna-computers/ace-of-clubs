# Plan 14.25b: the RAM drive in the File Manager

## Goal

The File Manager (`programs/wm/files/`) shows `/tmp` among the drives with a RAM-chip
icon of its own, and Refresh (F5) reads the drive list again, so a RAM drive created
or deleted while Files is open shows up or disappears.

Needs 14.25a (`ace_fs_ram_create`, `/tmp`). Do it after 9.21 (`files-home.md`), which
changes `fv_roots`: build on its version.

## Decisions

The entry is `modules/kernel/filesystem.md` "RAM drive `/tmp` (14.25)". Files gets no
menu item to create or delete the drive. The drive is recognized by its path: the
`ace_fs_mounts` entry whose `path` is `/tmp`. No new field.

## Code facts (checked)

- `programs/wm/files/files_view.c:110` `fv_roots()` adds every entry of `/` except
  `mq`, all with `files_icon_drive()`. After 9.21 a `home` root comes first.
- `programs/wm/files/files_icons.c` draws the icons in code
  (`draw_drive`, `upload_one(&drive_slot, ...)`, `files_icon_drive()`).
- `programs/wm/files/files.c:206` `refresh()` calls `fv_refresh_tree(&app.v, dir)`
  (`files_view.c:198`), which refills only the current folder's node, and walks up to
  the nearest folder that still exists. The roots are never read again.

## Steps

1. **Icon.** Add `draw_ram()` to `files_icons.c`: a chip with pins on both long sides,
   the same size and palette as the drive icon. Add `files_icon_ram()`, and give
   `fv_roots` that icon for `tmp`.
2. **Roots on Refresh.** Add `fv_refresh_roots(fview *v)` to `files_view.c`. It reads
   `/` again, adds the volume roots that are new (in `/`'s order, after `home` and the
   existing ones; the tree is short, so a full rebuild of the volume roots is fine if
   the tree widget makes in-place insertion awkward: keep `home` and keep the
   selected and expanded state of the roots that stay), and removes the roots that are
   gone. `refresh()` calls it first. If the current folder was under a removed root,
   the existing walk-up already lands on `/`.
3. **Docs.** `doc/user/apps/gui/files.md`: `/tmp` in the drives list, and that Refresh
   also picks up drives that appeared or went away (the RAM drive, a card mounted from
   the shell). Update the Code map in `modules/apps/files.md` if a function is added.
4. **Tests.** See below. Then run `make test` and
   `make board-test BOARD_TEST_ARGS="files"`, move 14.25b to Part 2 of `TASKS.md`
   (and 14.25 itself, now that both parts are done), delete this plan file, commit and
   push.

## Tests

- Host: if `files_view.c` has a host test with a fake `/` listing, add cases for
  Refresh with a root added, with one removed (the current folder under it moves to
  `/`), and with nothing changed (the tree is untouched, the selection is kept). If no
  such test exists, add the roots diff as a small pure function
  (`fv_roots_diff(old names, new names)` -> add/remove lists) and test that.
- Board (`files.t`): if it drives Files, check that `/tmp` is listed. With
  `ramdisk delete` and then F5 (see how `files.t` sends keys), it is gone. With
  `ramdisk create` and F5, it is back. If `files.t` can't observe the tree, leave it
  to the hand check.
- By hand (COVERAGE "Checks by hand"): the RAM icon looks right next to the drive
  icon, and F5 after `ramdisk delete`/`create` in a terminal updates the tree.

## Open

- Nothing provisional.
