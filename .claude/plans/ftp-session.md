# 17.2a2: FTP library, the session (`sdk/ftp/ftp.h`)

## Goal
The FTP client session over sockets, on 17.2a1's parsers: connect and log in, then list, get, put and the small commands, every call blocking with a timeout and a cancel fd. Host-tested against a fake server thread; the board is tested by 17.2b.

Needs 17.2a1.

## Decisions
- `.claude/modules/apps/ftp.md`, entry "FTP (17.2)": scope, the session API shape, passive address, timeouts, UTF-8, anonymous login.
- `ftp.h`:
  ```c
  typedef struct ftp ftp_t;
  #define FTP_TIMEOUT_MS 15000         // connect and each reply
  #define FTP_DATA_IDLE_MS 30000       // a data connection with no bytes moving
  // Connect, read the greeting, log in (user NULL or "": anonymous / "anonymous@"; pass NULL:
  // none sent unless the server asks with 331, then ""), FEAT, OPTS UTF8 ON when listed,
  // TYPE I. timeout_ms <= 0: FTP_TIMEOUT_MS. cancel_fd as http_run's (-1: none; the byte
  // is left unread). NULL with errno and err set ("HOST: reason" or the server's text).
  ftp_t *ftp_open(const char *host, int port, const char *user, const char *pass,
                  int timeout_ms, int cancel_fd, char *err, size_t err_size);
  // QUIT (waits at most 1 s for its reply), close, free. NULL is fine.
  void ftp_close(ftp_t *f);
  // The last failure's text (the server's reply, or "HOST: reason"); "" if none.
  const char *ftp_error(const ftp_t *f);
  // Change the cancel fd for the next calls (the GUI's worker gets a new one per job).
  void ftp_set_cancel_fd(ftp_t *f, int cancel_fd);

  // Progress: done bytes, total (-1: unknown). Nonzero return aborts with ECANCELED.
  typedef int (*ftp_progress_cb)(int64_t done, int64_t total, void *ctx);

  // The list of path (NULL: the current folder) in *out (n entries, free with
  // ftp_entries_free), server order. *skipped (may be NULL) = lines no format matched.
  int ftp_list(ftp_t *f, const char *path, ftp_entry **out, int *n, int *skipped);
  // RETR remote into fd (written fully; short writes retried), total from SIZE when it
  // answers. PUT reads fd to EOF and STORs it; total from fstat when fd is a regular file.
  int ftp_get(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx);
  int ftp_put(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx);
  // PWD into out (the quoted path, "" doubled as " decoded).
  int ftp_pwd(ftp_t *f, char *out, size_t size);
  int ftp_cwd(ftp_t *f, const char *path);
  int ftp_mkdir(ftp_t *f, const char *path);
  int ftp_rmdir(ftp_t *f, const char *path);
  int ftp_delete(ftp_t *f, const char *path);
  int ftp_rename(ftp_t *f, const char *from, const char *to);   // RNFR + RNTO
  int64_t ftp_size(ftp_t *f, const char *path);                 // -1 and errno if unknown
  ```
  Every int call: 0, or -1 with errno and `ftp_error` set.
- errno from replies: 530/532 -> EACCES; 550 -> ENOENT; 552/452 -> ENOSPC; 553 -> EINVAL; 421, or the control connection closed -> ECONNRESET, and the session is dead; other 4xx/5xx -> EIO; a reply that can't be parsed -> EPROTO. Timeouts ETIMEDOUT, cancel ECANCELED.
- **A dead session:** after ECONNRESET, ETIMEDOUT, ECANCELED or EPROTO during any call, the control connection's state is unknown: the session closes its sockets and every later call fails with ENOTCONN (`ftp_error`: "not connected"). Callers reconnect (the GUI does it silently, 17.2c1). No ABOR: simpler, and many servers handle it badly.
- Passive: EPSV unless it failed once in this session (then PASV for the rest); the data socket connects to the control socket's peer address (`getpeername`) and the port from the reply, through `net_connect_to` (`sdk/util/net_util.h`). The data connection is opened before RETR/STOR/LIST/MLSD is sent; the 1xx mark is read, data moved, the data socket closed (put: closed to signal EOF), then the 226/250 read.
- A path with CR or LF is refused (EINVAL) before anything is sent.
- Reads and writes wait with `poll` on the socket and cancel_fd (the pattern of `sdk/http/http_client.c`); a get or put that moves no byte for `FTP_DATA_IDLE_MS` fails ETIMEDOUT.
- Debug: `ftp_set_trace(ftp_t *f, FILE *out)` prints each command and reply line (`> CMD`, `< 220 ...`), the password as `PASS ****` (used by `ftp -v`, 17.2b).
- Recipe `ACE_FTP` = the four `sdk/ftp/*.c` + `ACE_UTIL_NET`, in `sdk/ace.mk` (next to `ACE_HTTP`, `:91`) and `sdk/ace-program.cmake` (`:104`).

## Steps
1. `sdk/ftp/ftp.[ch]`: the session as above.
2. The recipe in both build files.
3. Host test `sdk/ftp/test/test_ftp_session.c`: a fake server thread (pattern: `sdk/http/test/test_http_client.c:84`) speaking a scripted dialog per case on loopback (control listener plus a passive listener whose port it puts in the EPSV/PASV reply). Entry in `test/host.mk` like `test_http_client` (`:341`: `-D_DEFAULT_SOURCE ... -pthread`), with `../sdk/util/net_util.c`.
4. Docs: new `doc/developer/ftp.md` (the three headers: what each call does, errors and errno, limits, the dead-session rule, `ACE_FTP`; an example: open, get to stdout, close), following `.claude/DOCUMENTATION.md` and `doc/developer/http.md`; link it from `doc/README.md` (next to the HTTP library, `:41`) and `doc/developer/libs.md` (`:4`).
5. Code map in `.claude/modules/apps/ftp.md`: `ftp.[ch]`, the test, `ACE_FTP`.

## Tests (`test_ftp_session.c`)
- Login: anonymous (sends `USER anonymous`, `PASS anonymous@`); user+pass; a 230 right after USER (no PASS sent); 530 -> NULL, EACCES, err has the server text; a 421 greeting -> ECONNRESET; FEAT with UTF8 -> `OPTS UTF8 ON` sent; FEAT answered 500 -> carries on.
- List: MLSD used when FEAT has it, LIST otherwise; a garbage line counted in `*skipped`; an empty folder -> n 0; 550 -> ENOENT.
- Get: 100 KB file arrives byte-exact through a pipe; SIZE used as total; progress reaches total; a callback returning 1 -> ECANCELED, then the next call ENOTCONN; the server closing the data connection early then sending 426 -> EIO; data silent beyond a shortened idle timeout (set a small `timeout_ms`, and a test hook or constant override for idle) -> ETIMEDOUT.
- Put: 100 KB from a file; the server receives it all; 553 -> EINVAL.
- EPSV refused (500) -> PASV used, and PASV again on the next transfer without trying EPSV; PASV's address `10.9.9.9` ignored (the test server only listens on 127.0.0.1).
- Small calls: PWD with `"/a ""b"""` -> `/a "b"`; CWD 250; MKD 257; RMD, DELE; RNFR 350 + RNTO 250; RNFR 550 -> ENOENT, RNTO not sent; SIZE 213 -> number, 550 -> -1 ENOENT.
- Cancel: a server that stalls a reply; another thread writes cancel_fd -> ECANCELED in under 1 s.
- A path with "\r\n" -> EINVAL, nothing sent.
- Trace output: `PASS ****`.

## Open
- The idle timeout's value (30 s) is provisional (OPEN_QUESTIONS "FTP (17.2)").
