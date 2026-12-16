# 16.38b: File Manager list with icons, size and date

Goal: Files' right pane shows an icon per row (folder, executable, other
file), and Name / Size / Modified columns; icons have a transparent
background. Needs 16.38a (`ui_list_set_icon_size`, `ui_list_set_icon`,
`ui_list_set_columns`; `doc/developer/gui/ui-widgets.md` "List box").

## Decisions

files.md DECISIONS "List icons and columns (16.38)". What the code needs:

- Transparency: the FVB header's 8th byte (transparent color,
  `files_icons.c:44-45`, now 255) becomes 0: color 0 is not drawn. All icons
  are drawn on a zero (transparent) buffer, as now.
- `files_icons.[ch]`: add `files_icon_file()` and `files_icon_exec()`, uploaded
  in `files_icons_upload` with the others (so `UI_LOST` re-uploads them,
  `files.c:744`). File: a white page (fill 15, edge 8) about 3..12 x 1..14 with
  the top-right corner folded (a 3 px diagonal in 8). Exec: a window, edge 8,
  title bar 2 rows in blue (1 or the theme's title color index), body 15,
  about 1..14 x 2..13. Exact pixels are DEVELOP's.
- `fv_entry` (`files_view.h:14-17`) gains `bool is_exec; off_t size; time_t mtime;`,
  filled from the `stat` that `entry_is_dir` already does (`files_view.c:33-41`;
  make it fill the entry). `is_exec`: not a folder and `st_mode & S_IXUSR`.
- Pure helpers in `files_view.c` or a small `files_fmt.[ch]` (host-tested;
  add it to the Code map in files.md if new):
  - size: `< 1024` -> `"%d B"`; `< 1024*1024` -> one decimal `"%.1f KB"`;
    else `"%.1f MB"` (1536 -> `1.5 KB`, 1048576 -> `1.0 MB`); folders `""`.
  - date: `localtime_r` -> `YYYY-MM-DD HH:MM`; `""` when mtime is 0.
- Row text: `name\tsize\tdate`, no trailing `/` for folders (`row_text`,
  `files_view.c:200`). The non-UTF-8 fallback (`add_row`) still replaces bytes
  >= 0x80 in the name only.
- Setup in `files.c` next to the tree's (`files.c:727`):
  `ui_list_set_icon_size(list, 16, 16)`, columns {"Name", 0, left},
  {"Size", 70, right}, {"Modified", 110, left}. Each added row gets the
  folder, exec or file icon.
- Check every place that relied on the `/` suffix or on `ui_list_text`
  (grep `ui_list_text` and `'/'` in `programs/wm/files/`); selection and paths
  go through the row data (entry index), so likely none.

## Steps

1. Transparency byte; the two new icons.
2. `fv_entry` fields, stat fill, format helpers, row text, icons per row.
3. Columns and icon size set up in `files.c`.
4. Host tests in `programs/wm/files/test/test_files.c`.
5. Docs: `doc/user/apps/gui/files.md` (the list: icons, columns, no `/`);
   files.md Code map lines for changed/new files.
6. `make test`, `make`; on the board, open Files on `/sd` and `/sys` and take a
   screenshot (`kernel/tools/screenshot.py`) if the WM runs; the look is
   otherwise a check by hand (add it to COVERAGE "Checks by hand").
7. Commit, delete this plan, update the TASKS.md row.

## Tests (host)

- Size: 0 -> `0 B`, 1023 -> `1023 B`, 1024 -> `1.0 KB`, 1536 -> `1.5 KB`,
  1048575 -> `1024.0 KB` (what the rule gives; accepted), 1048576 ->
  `1.0 MB`, 5 GB-ish off_t if off_t is 64-bit.
- Date: a fixed time_t with TZ=UTC gives the expected string; 0 gives `""`.
- Row text: a folder `docs` -> `"docs\t\t2026-..."`; a file -> name, size, date;
  ROM file (mtime 0) -> `"name\t12 B\t"`.
- Icon pick: folder -> folder icon, exec file -> exec icon, other -> file icon
  (a pure `fv_icon_kind(entry)` returning an enum makes this testable).
- Icon images: the header's transparent byte is 0 (test the built buffer if
  the builder is split from the upload; otherwise skip).

## Docs

- Changes `doc/user/apps/gui/files.md`.

## Open

- Nothing provisional.
