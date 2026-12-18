# 17.2h2: `ftpwin` opens files on a double click

## Goal
A double click or Enter on a file opens it as File Manager does. A local file opens at once. A
remote file is first downloaded to a temporary folder, then opened. Today `on_activate` does
nothing for files (`programs/wm/ftpwin/ftpwin.c:1001-1022`, "files: no action in this pane
yet").

Needs 17.2h1 (`sdk/util/open_util.h`, `open_file`, recipe `ACE_UTIL_OPEN`).

## Decisions
- `.claude/modules/apps/ftp.md`, entry "Opening files from ftpwin (17.2h)".
- What the code needs beyond the entry:
  - `kernel/main/rom.cmake:84`: add `${ACE_UTIL_OPEN}` to `program_sources_ftpwin`. 17.2e2
    changes the same line (`ACE_UI` becomes `ACE_UI_BM`): keep whichever is there.
  - Temp folder: `/tmp/ftpwin` when `stat("/tmp")` is a folder, else `/sd/tmp/ftpwin`. Create
    the parents as needed (`/sd/tmp`, mode 0755). It is chosen at each open, since the RAM
    drive can be created or deleted while ftpwin runs. The temp file is `FOLDER/NAME`, NAME
    being the remote entry's name.
  - At start (in `main`, before the window), remove the regular files in both temp folders,
    if they exist (not recursive: ftpwin puts no folders there). A failure logs
    `ftpwin: PATH: error` and goes on.
  - The size rule is a pure helper in `ftp_pane.[ch]`, host-tested:
    `fp_open_rule fp_open_check(int64_t size, int64_t free)` returns `FP_OPEN_GO`,
    `FP_OPEN_ASK` or `FP_OPEN_NO_ROOM`. NO_ROOM when `size >= 0 && size > free`, ASK when
    `size > FP_OPEN_ASK_BYTES` (1024 * 1024), else GO. Unknown size (-1) is always GO.
    `free` comes from `ace_fs_mounts` (`<ace/fs.h>`, `ace_mount_t.free`): the entry `/tmp`
    or `/sd`. When that entry is missing, use `INT64_MAX`.
  - Messages (title "FTP", like `ftpwin.c:374`):
    - ASK: `Download NAME (2.3 MB) to open it?`, `UI_MB_YES_NO | UI_MB_QUESTION`, size from
      `size_text` (`ftpwin.c:419`).
    - NO_ROOM: `NAME (3.0 MB) doesn't fit in /tmp (900 KB free). Use < Download to copy it
      elsewhere.` (`/sd` in place of `/tmp` when that is the drive), `UI_MB_OK | UI_MB_ERROR`.
    - open failure: `Can't open NAME: error`, or `Can't open NAME: PROG: error` when
      `open_file` set `prog` (Files' wording).
  - Queue: a new kind `FQ_OPEN` added at the end of `fq_kind` (`ftp_queue.h:11`), so
    `log_verb`'s table (`ftpwin.c:428`) gets `"GET"` last. It is a download in every way:
    `is_file_kind`, `pump` (opened `O_WRONLY|O_CREAT|O_TRUNC`, `FJ_GET`), `show_progress`
    ("Downloading"), `xfer_close_file`'s partial removal (`ftpwin.c:226`). Grep `FQ_DOWN` (12
    places) and decide for each. On success, `transfer_ended` calls
    `open_file(cur.local, &prog)` and logs `ftpwin: open PATH: PROG` to stderr. It does not
    set `xf.any_down`: the local pane does not need a reload. On failure or Stop there is no
    open, and the usual summary shows. No overwrite question.
  - `on_activate` for a file: local side calls `open_file` on `app.path[LOCAL]/name`. Remote
    side: if `app.busy != IDLE`, `say("Busy: wait or press Stop")` and return. Otherwise
    choose the folder, check, ask, then `batch_begin`, `fq_add(FQ_OPEN, tmp, remote, size)`,
    then `start_work` (or whatever `start_transfer` uses to start the queue,
    `ftpwin.c:788-857`). A link that is not a folder (`fp_is_folder` false) counts as a file.
    The `..` row and folders behave as now.

## Steps
1. `ftp_pane`: `fp_open_check` and its tests in `test/test_ftp_pane.c`: GO at exactly 1 MB,
   ASK at 1 MB + 1, NO_ROOM when size > free (and NO_ROOM wins over ASK), GO for -1 with
   free 0, GO for 0 bytes.
2. `ftp_queue.h`: `FQ_OPEN`. Add one `test_ftp_queue.c` case: it queues and is taken like
   the others.
3. `ftpwin.c`: temp folder choice and cleanup at start, `on_activate`, `FQ_OPEN` through
   `pump` and `transfer_ended`, the messages. `rom.cmake`.
4. `make test` passes. Build the firmware.
5. Board, in test mode (DECISIONS "Hand drives in test mode (17.2f)"), with `ftpserv.lua` as in
   `test/board/ftp.t`, if TEST.lock is free. The battery cannot click (`ftpwin.t`), so use a
   temporary hook or leave the checks to Andre. Check: a remote `.txt` opens in notepad from
   `/tmp/ftpwin`; a local `.md` opens in mdview; a file over 1 MB asks; Stop during the
   download opens nothing and leaves no partial file; a restart empties `/tmp/ftpwin`.
   List whatever is not driven under COVERAGE "ftpwin.t" (Checks by hand).
6. Docs: in `doc/user/apps/gui/ftp.md`, the panes paragraph (line 33: a double click on a
   file opens it) and a new section "## Opening files" covering the temp folders, the 1 MB
   question, the no-room message, cleanup at start, and that edits to the copy are not
   uploaded. Link Files' "Opening" list in `doc/user/apps/gui/files.md` for which program.
   `.claude/modules/apps/ftp.md` Code map: `FQ_OPEN`, `fp_open_check`, `ACE_UTIL_OPEN` in
   `program_sources_ftpwin`.
7. Delete this plan in the same commit.

## Open
Nothing.
