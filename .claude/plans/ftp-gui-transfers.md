# 17.2c2: `ftpwin`: Download, Upload, the queue

## Goal
Move files between the panes with the Download and Upload buttons: a queue of transfers run one at a time by the worker, progress and speed on the status line, Stop, and a Yes/No question before overwriting. Files only (folders are 17.2c3).

Needs 17.2c1.

## Decisions
- `.claude/modules/apps/ftp.md`, entry "FTP (17.2)": queue one at a time, Stop deletes the partial file, overwrite asks Yes/No.
- **Buttons:** between the two halves of the split, a narrow column (32 px) with `>` (Upload, local -> remote) and `<` (Download); each enabled when its source pane has at least one selected file row (not `..`, not a folder: folders give "folders: not yet" on the status line until 17.2c3) and the remote pane is connected. Same actions in a Transfer menu: Upload Ctrl+U, Download Ctrl+D, Stop Esc.
- **Queue** (`ftp_queue.[ch]`, pure, host-tested): items `{dir (UP/DOWN), local path, remote path, size}`; add, next, cancel all, count, total bytes. The selected files are queued in pane order; the UI thread feeds the worker the next item when it reports DONE/FAILED/CANCELLED.
- **Overwrite check, before queueing:** download: `stat` the local target; upload: the target's name in the remote pane's current listing (no extra round trip). For each existing target, a message box `NAME exists. Replace it?` with Yes / No / Cancel (`UI_MB_YES_NO_CANCEL`, `sdk/ui/ui.h:980`): No skips that file, Cancel queues nothing more.
- **Download:** the UI thread opens the local file (`O_WRONLY|O_CREAT|O_TRUNC`, into the local pane's folder, the remote base name) and gives the fd to the worker (`fj_req.fd`, FJ_GET); on FAILED or CANCELLED it closes and `unlink`s it; on DONE closes it and refreshes the local pane (keeping the scroll and selection by name). **Upload:** opens the local file read-only, FJ_PUT to `remote dir/name`, refreshes the remote listing after the last item of the batch.
- **Status line** during a transfer: `Downloading NAME (2 of 5)  123 KB / 456 KB  27%  45 KB/s`, from FJ_PROGRESS messages (the worker sends one at most every 16 KB or 250 ms); after the batch: `5 files, 1.2 MB in 9 s` or `3 files done, 1 failed: NAME: error text`. Failures don't stop the batch; the last error stays on the status line and each one is logged to stderr (`ftpwin: GET /pub/a: error text`).
- **Stop** (Esc, the Refresh button reading Stop as in 17.2c1): cancels the running transfer and drops the rest of the queue; status `Stopped`. The worker reconnects on its next request (17.2c1).
- Listing requests and transfers share the worker: browsing the remote pane during a transfer is refused with `busy: transfer running` on the status line (local browsing is free). Simpler than a second session; revisit if it annoys.
- Closing the window during a transfer: a Yes/No box `A transfer is running. Stop it and quit?`.

## Steps
1. `ftp_queue.[ch]` and `programs/wm/ftpwin/test/test_ftp_queue.c` (add/next order, cancel all, totals); entry in `test/host.mk`.
2. FJ_GET and FJ_PUT in `ftp_job.c` (the progress callback writes FJ_PROGRESS); extend `test_ftp_job.c`: a GET to a pipe arrives whole with progress messages; a cancelled PUT -> CANCELLED.
3. `ftpwin.c`: the button column, the Transfer menu, the overwrite check, the queue loop, status, Stop, the quit question.
4. Board test, extending `test/board/ftpwin.t`: the window can't be clicked from the battery, so give `ftpwin` a test hook only if one already exists for other windows (check how `files.t` drives Files; if it uses `wm` key injection, select a remote row and press Ctrl+D the same way). Check: the file appears in the local folder byte-exact (`cmp`), the log lines, an upload to the server root (`cmp` in ROOT), `-drop` on the server -> the partial file is gone and the log has the error. If the battery cannot drive the window, leave transfers to the hand checks and say so in COVERAGE.
5. Docs: `doc/user/apps/gui/ftp.md` gets Download/Upload, the queue, Stop, overwrite.
6. Code map in `.claude/modules/apps/ftp.md`: `ftp_queue`, the tests.

## Open
- Browsing the remote side during a transfer is refused (provisional; OPEN_QUESTIONS "FTP (17.2)").
