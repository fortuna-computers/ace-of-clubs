# FTP (`sdk/ftp/`, `/sys/sh/ftp`, `/sys/wm/ftpwin`, task 17.2)

The FTP client library and the two programs on it: the command-line client `ftp` (17.2b, `programs/sh/ftp/`) and the two-pane GUI client `ftpwin` (17.2c, `programs/wm/ftpwin/`). Behavior: `doc/developer/ftp.md` (the library), `doc/user/apps/shell/ftp.md` and `doc/user/apps/gui/ftp.md` (the programs), all written by DEVELOP.

## Code map

(Extended by each 17.2 subtask.)

- `sdk/ftp/ftp_url.[ch]` (17.2a1): `ftp://` URL parse and format, percent-decoding, own parser (no I/O).
- `sdk/ftp/ftp_reply.[ch]` (17.2a1): `ftp_reply_feed` assembles single and multi-line replies from bytes; `ftp_parse_epsv`, `ftp_parse_pasv`, `ftp_parse_feat`.
- `sdk/ftp/ftp_list.[ch]` (17.2a1): MLSD, Unix LIST and DOS/IIS LIST lines into `ftp_entry`; own civil-date arithmetic (no `timegm`).
- `sdk/ftp/ftp.[ch]` (17.2a2): the session (`ftp_open` ... `ftp_rename`); `fail()` kills the session on ECONNRESET/ETIMEDOUT/ECANCELED/EPROTO, `reply()`/`cmd()` the control channel, `data_open()` EPSV then PASV, `xfer_begin/xfer_end/xfer_abort` frame a transfer. Recipe `ACE_FTP` (`sdk/ace.mk`, `sdk/ace-program.cmake`).
- `programs/sh/ftp/` (17.2b, `/sys/sh/ftp`): `ftp.c` (arguments, the one-shot download/list/upload), `ftp_shell.c` (the prompt and its command table), `ftp_xfer.c` (what both share: messages, password prompt, progress meter, `cli_get/put/list/open`), `ftp_fmt.[ch]` (pure: long listing line, word splitter; host test `test/test_ftp_cli.c`). Stack 16 KB (`rom.cmake`), peak not measured. The meter is a copy of fetch's formatting (moving it to `sdk/util/` was not done: it would change fetch).
- `programs/tests/ftpserv.lua` (17.2b): the test server (`/sys/tests/ftpserv.lua PORT ROOT [-once -nomlsd -noepsv -dos -drop -slow]`); `test/board/ftp.t` uses it, one port per case. `-once` ends it when the first client has gone (the plan said "after QUIT": a failed session never sends QUIT).
- `sdk/ftp/test/test_ftp_session.c` (17.2a2): host test, a scripted fake server thread on loopback (`step_t` table: expected command, reply, data action).
- `sdk/ftp/test/test_ftp_parse.c` (17.2a1): host test of the three (`test/host.mk`).

## Decisions

- **2026-12-17, FTP (17.2).** Andre's choices:
  - **Scope:** plain FTP only, passive mode only (EPSV, then PASV), anonymous or user/password login, binary transfers only (`TYPE I`). No FTPS, no active mode, no ASCII mode, no resume (`REST`). Why: passive works behind NAT and on Wi-Fi; FTPS (TLS session reuse on the data connections) would double the tricky parts; a later task if wanted.
  - **Library** `sdk/ftp/` (recipe `ACE_FTP`, like `ACE_HTTP`/`ACE_GOPHER`): a session handle (`ftp_open` ... `ftp_close`), every call blocking with a timeout and a `cancel_fd` (as `http_run`); transfers to/from an fd with a progress callback; listings as an array of entries (name, type, size, mtime), from MLSD when the server has it, else LIST (Unix and DOS/IIS formats; lines that match neither are skipped and counted). Its own small URL parser (`ftp_url.h`): `sdk/http/url.h` refuses other schemes (`sdk/http/url.c:68-70`) and stays HTTP-only. Why: an fd covers file, stdout and pipe; the GUI's worker and Stop button work as in 17.1.
  - **CLI** `ftp`, both styles in one program: one-shot (`ftp URL` gets a file or lists a folder; `ftp -u FILE URL` uploads) and interactive (`ftp host` or no argument: an `ftp>` prompt with the BSD commands, read from stdin, so a here-document scripts it).
  - **GUI** `ftpwin`: two panes (local left, remote right) with Files' icons and columns, Upload/Download buttons between them, a transfer queue with progress on the status line, then drag and drop between the panes and folder transfers. Start menu "FTP" in `[Internet]`.
  - **File icons move to the widget library** (`sdk/ui/ui_fileicons.h`, from `programs/wm/files/files_icons.[ch]`); Files and `ftpwin` both use it. Why: no program reaches into another's folder.
  - **Tests:** a test-only FTP server in Lua on LuaSocket (`/sys/tests/ftpserv.lua`), on loopback, with fault switches (no MLSD, no EPSV, error replies, a dropped data connection); plus one check by hand against a real server. Why: no Wi-Fi, no PC and no new dependency; pyftpdlib or a public server can't inject faults.
  - **Defaults** (sheet, all accepted): names `ftp`/`ftpwin`; anonymous login is `anonymous`/`anonymous@`; a user without a password: the CLI asks with echo off, the GUI has a password field; passwords never stored, the GUI remembers the last host, port and user in config (`ftp.host`, `ftp.port`, `ftp.user`); the PASV reply's address is ignored (the control connection's peer is used, as curl and FileZilla do); `OPTS UTF8 ON` when FEAT lists UTF8, else names are bytes; timeouts 15 s to connect and per reply, 30 s idle on a data connection; a URL's path is absolute (`ftp://host/pub/x` = `/pub/x`, not RFC 1738's relative path); CLI `get` without a local name saves the base name in the current folder and overwrites (BSD), progress on stderr when it is a tty, `-q` silences; no `mget`/`mput`/wildcards; GUI transfers one at a time, Stop deletes the partial file, an existing file asks Yes/No; the remote pane has New Folder, Rename, Delete, the local pane only navigates and uploads; no Lua binding (LuaSocket has `socket.ftp`).
