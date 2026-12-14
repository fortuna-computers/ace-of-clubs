# Plan 8.6b4: `httpd` page: buttons, drag & drop and upload progress

Goal: manage files from a browser. The folder listing (8.6b2) gets a small script: Upload, New
folder, Rename, Delete, and files dropped on the page upload to the folder shown, each with a
progress bar. It uses only the methods of 8.6b3. Needs 8.6b3. One layer; effort S.

## Decisions
See networking.md, DECISIONS "HTTP file server (8.6b) planned". What the code needs besides:

- The script and its CSS are real files, `programs/etc/httpd/page.js` and `page.css`, packed in
  `/sys/etc/httpd/` (add `etc/httpd` to `rom_subdirs` in `kernel/main/rom.cmake`, as
  `etc/themes`). httpd reads them at each listing and inlines them into the page (`<style>` and
  `<script>` at b2's `<!-- page script -->` mark), so there are no extra URLs that could clash
  with the tree, and no external resources. A missing file: the listing is sent without it and
  a log line says so. b2's inline style moves into `page.css`.
- Plain JavaScript, no libraries; it must work in current Firefox and Chrome.
- Requests: same-origin, so the browser sends the Basic credentials it already has.
  Uploads use `XMLHttpRequest` (`fetch()` has no upload progress); the rest use `fetch()` with
  methods `MKCOL`, `MOVE`, `DELETE`.
- Toolbar at the top: **Upload** (a hidden `<input type=file multiple>`), **New folder**
  (`prompt()` for the name). Per row: **Rename** (`prompt()` with the old name, sends `MOVE`
  with `Destination` = same folder + new name), **Delete** (`confirm()`; for a folder the text
  says "and everything in it").
- Drag & drop: the whole page is the drop target; while files are dragged over it, an outline
  and the text "Drop to upload to /sd/..." show. Only files: an entry whose `webkitGetAsEntry()`
  is a directory is skipped and listed in the status line ("folders are not uploaded").
- Overwrite: before uploading, names already in the listing (`data-name` of non-folder rows) are
  collected; if any, one `confirm()` lists them ("Replace 2 files: a.txt, b.txt?"); Cancel skips
  only those.
- Uploads run one at a time (the server allows 4 connections and the SD card is the bottleneck);
  each file shows a row in an upload panel with name, a `<progress>` bar and percent, then
  "done" or the server's error text. When all are finished the page reloads (`location.reload()`)
  unless one failed (then a "Reload" link).
- Errors of the other actions: the server's plain-text body in a status line at the top.
- Names typed in prompts: refuse empty names and names with `/` in the page before sending;
  everything else is percent-encoded with `encodeURIComponent`.
- Under `/sys` (read-only) the buttons are not shown (the page knows its path); `/` shows none.

## Steps
1. `programs/etc/httpd/page.css`, `page.js`; `rom_subdirs` entry.
2. `httpd.c` / `httpd_list.c`: inline the two files at the mark (read once per listing; small).
   Give the listing what the script needs: `<body data-path="/sd/x/" data-writable="1">`.
3. Host test (`test_httpd_list`): the body attributes for `/sd/x/`, `/sys/`, `/`; the CSS/JS
   texts passed in appear in the output once, at the mark.
4. Board test (`httpd.t`, append): GET `/sd/` contains `data-writable="1"` and a known line of
   `page.js` (e.g. its first comment); `/sys/` has `data-writable="0"`.
5. Docs: `doc/user/apps/shell/httpd.md`: "In a browser" section (what the buttons do, drag &
   drop, overwrite question, folders not uploaded, one upload at a time), with a screenshot of
   the page taken on the PC if handy. networking.md's httpd line: add the two files.

## Tests
- `make test`; `BOARD_TEST_ARGS="httpd" make board-test`.
- By hand in Firefox and Chrome on the LAN (COVERAGE "Checks by hand"): upload with the button
  (3 files), drag & drop (2 files + 1 folder: folder skipped and named), overwrite question
  (Cancel and OK), new folder, rename a file and a folder, delete a file and a non-empty folder,
  a 5 MB upload's progress bar moves, the buttons are absent under `/sys`, a name with a space
  and an accent round-trips.

## Open
- Dropping folders (upload a tree with MKCOL + PUT) is left for later if wanted.
