# 17.2c1: `ftpwin`, the window: two panes, Connect, browsing

## Goal
The FTP GUI client's window: the file icons moved into the widget library, a two-pane window (local folder left, remote folder right) with a Connect dialog, browsing both sides, and the remote listing fetched off the UI thread. Transfers are 17.2c2; remote file operations and drag and drop are 17.2c3.

Needs 17.2a2. Independent of 17.2b (but `ftpserv.lua` from 17.2b is used by its board test: do 17.2b first).

## Decisions
- `.claude/modules/apps/ftp.md`, entry "FTP (17.2)": two panes, Files' icons and columns, the icons into `sdk/ui/ui_fileicons.h`, the remembered host/port/user, Start menu.
- **Icons:** `git mv programs/wm/files/files_icons.[ch] sdk/ui/ui_fileicons.[ch]`, renaming `files_icons_upload` -> `ui_fileicons_upload` and `files_icon_X` -> `ui_fileicon_X` (drive, folder, file, exec, home). It is part of `ACE_UI` by its name (`ui_*.c`, `sdk/ace.mk:57`, `sdk/ace-program.cmake:68`); its header is public, so list it on the widget page (`doc/developer/gui/`, where the list box's icons are described). Files' 17 uses (`files.c`, `files_view.c`) switch in the same commit.
- **Size and date text:** `programs/wm/files/files_fmt.[ch]` (`ff_size`, `ff_date`, pure) is needed too. It moves to `sdk/util/fmt_util.[ch]` as `fmt_size`/`fmt_date`, recipe `ACE_UTIL_FMT` next to `ACE_UTIL_FILE` (`sdk/ace.mk:94` and the cmake twin), with its host test moved along (now inside `test_files`, `test/host.mk:247`). Provisional (OPEN_QUESTIONS "FTP (17.2)"): Andre approved the icons' move; this one follows the same reason.
- `programs/wm/ftpwin/`: `ftpwin.c` (window, menus, panes, status), `ftp_job.[ch]` (the worker: owns the `ftp_t`, runs one request at a time; no UI calls), `ftp_pane.[ch]` (fill a list box from entries: sort folders first then by name, case-insensitive; the `..` row; columns), `ftp_conn.[ch]` (the Connect dialog).
- **Worker** (`ftp_job.h`), the pattern of `gopher_job` (`.claude/plans/gopher-gui.md`, or `programs/wm/gopherwin/gopher_job.h` once built):
  ```c
  typedef enum { FJ_CONNECT, FJ_LIST, FJ_GET, FJ_PUT, FJ_MKDIR, FJ_RMDIR, FJ_DELETE, FJ_RENAME } fj_op;
  typedef struct { fj_op op; char *a, *b; int fd; } fj_req;     // a/b: paths (malloc'd)
  typedef enum { FJ_PROGRESS, FJ_DONE, FJ_FAILED, FJ_CANCELLED } fj_kind;
  typedef struct { fj_kind kind; int64_t done, total; } fj_msg; // what the pipe carries
  // A worker thread (16 KB stack) for one server; *msg_fd: watch it, read whole fj_msg.
  ftp_job *ftp_job_new(const char *host, int port, const char *user, const char *pass, int *msg_fd);
  int ftp_job_submit(ftp_job *j, const fj_req *r);    // EBUSY while one runs
  void ftp_job_cancel(ftp_job *j);                     // one byte on the cancel pipe
  // After DONE/FAILED/CANCELLED: the result. List: *entries/*n (caller frees); error text.
  void ftp_job_result(ftp_job *j, ftp_entry **entries, int *n, char *err, size_t err_size);
  void ftp_job_free(ftp_job *j);                       // cancel, join, ftp_close, close pipes
  ```
  The worker reconnects (`ftp_open` again, same credentials) before a request when the session is dead (ENOTCONN), so Stop or a dropped link costs only the request. Only 17.2c1's ops (CONNECT, LIST) need to work here; the enum lists the rest for 17.2c2/c3.
- **Window:** 760 x 440 (smaller if the screen is), resizable. A toolbar row: Connect..., Disconnect, Up (for the focused pane), Refresh. Below, a horizontal `ui_split` (`ui_split_new`, `sdk/ui/ui.h:959`): each half is a path label (`Local: /sd/x`, `host: /pub`) over a list box with icons (`ui_list_set_icon_size` 16x16) and columns Name (0 = the rest), Size (70, right), Modified (120). A column of two buttons between the halves is 17.2c2's (leave the split's two halves only now). Bottom: a status label.
- **Local pane:** starts in `$HOME` (or `/`); `opendir`/`stat`, folders first; double click or Enter on a folder opens it, on `..` goes up. Files: no action here.
- **Remote pane:** empty with "Not connected" until a connection; after login, lists the PWD. Double click/Enter on a folder or link: list `path/name`; if that fails with ENOENT on a link, treat it as a file (no action). `..` goes up (string-wise on the remote path, never above `/`). While a LIST runs the status says `Listing PATH...` and Stop (Esc, and the Refresh button reading Stop) cancels.
- **Connect dialog:** Host, Port (default 21), User (empty = anonymous), Password (`ui_field_set_password`, `sdk/ui/ui.h:509`); OK/Cancel. Pre-filled from `ace_config_get("ftp", "host"|"port"|"user", ...)`; on a successful login those three are saved with `ace_config_set` (never the password). Usage `ftpwin [URL]`: a URL fills the dialog and connects without showing it (if it has a user but no password, the dialog opens with the password field focused); a URL with a path lists that path.
- Errors: a failed connect shows a message box with `ftp_error`'s text; a failed listing goes to the status line. Each request logs one line to stderr (`ftpwin: LIST /pub: 12 entries` or `ftpwin: LIST /x: error text`) for the board test.
- Title: `host - FTP` when connected, `FTP` otherwise.
- Menus: File (Connect... Ctrl+K, Disconnect, Quit Ctrl+Q), View (Refresh F5 / Ctrl+R), Help (FTP Help: `/sys/wm/help` on `user/apps/gui/ftp.md`, as `mdview.c`'s `MDV_HELP`).
- `UI_LOST`: `ui_fileicons_upload()` again (as `programs/wm/files/files.c:716`).
- No WM: `ftpwin: can't reach the window manager: ...`, exit 1 (as `mdview`); a bad URL or extra args: exit 2.
- Stack: `set(program_stack_size_ftpwin 32768)` to start; measure and record.

## Steps
1. Move the icons and `files_fmt` as above; Files still builds and `make test` (its `test_files`) passes; `BOARD_TEST_ARGS="files"` passes. Commit this alone if convenient.
2. `ftp_job.[ch]` with a host test `programs/wm/ftpwin/test/test_ftp_job.c` (a fake server thread, reuse the scripted server from `sdk/ftp/test/test_ftp_session.c` by moving it to a shared test file if it is more than a few lines): CONNECT then LIST -> DONE with entries; a stalled LIST + cancel -> CANCELLED in under 1 s, then a LIST reconnects and works; a refused port -> FAILED with the host in the text. Entry in `test/host.mk`.
3. `ftp_pane.[ch]` (pure sort and row text; host test in the same file or `test_ftp_pane.c`): folders first, case-insensitive, `..` on top except at `/`; sizes through `fmt_size`; unknown size and date empty.
4. `ftpwin.c` and `ftp_conn.[ch]`; `kernel/main/rom.cmake`: `set(program_sources_ftpwin ${ACE_UI} ${ACE_FTP} ${ACE_UTIL_FMT})` (follow `program_sources_files`, `:107`) and the stack.
5. Start menu: `programs/etc/start.menu`, section `[Internet]` (created by 17.1d; if it is not there yet, add it after `[Accessories]`): `FTP = /sys/wm/ftpwin`.
6. Board test `test/board/ftpwin.t` (`% needs card`, modeled on `mdview.t`): usage exit 2; no WM exit 1; with the WM and `ftpserv.lua` on 5401: `ftpwin ftp://127.0.0.1:5401/sub/` with stderr to a file; after 2 s `wm list` shows `127.0.0.1 - FTP`, the log has `LIST /sub: N entries`, the server's LOG has the MLSD; config `ftp.host` is `127.0.0.1`; a refused port -> the log has the error line and the window stays. Add to `.claude/COVERAGE.md`; hand checks: the look of both panes, resizing the split, the Connect dialog, browsing a real server, Stop during a slow listing.
7. Docs: new `doc/user/apps/gui/ftp.md` (connect, browse, settings `ftp.host`/`ftp.port`/`ftp.user`, that passwords are not kept, plain FTP is unencrypted); links from `doc/README.md`, `doc/user/apps/gui/README.md`, `doc/user/network.md`. The widget page gets `ui_fileicons.h`; `doc/developer/util.md` gets `fmt_util.h`. 17.2c2/c3 extend the user page.
8. Code map in `.claude/modules/apps/ftp.md` (the program's files, tests, rom.cmake lines, stack peak); in `.claude/modules/apps/files.md`'s Code map, `files_icons`/`files_fmt` now point to `sdk/ui/ui_fileicons` and `sdk/util/fmt_util`; `.claude/modules/apps/ui.md` and `util.md` Code maps get the moved files.

## Open
- Window size and the 16 KB worker stack are provisional; so is the `files_fmt` move (OPEN_QUESTIONS "FTP (17.2)").
