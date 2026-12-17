# 17.2a1: FTP library, the pure parts (`sdk/ftp/`)

## Goal
The parts of the FTP library that need no network, host-tested: URLs, server replies (codes, multi-line, EPSV/PASV, FEAT) and directory listings (MLSD and LIST). 17.2a2 builds the session on them.

## Decisions
- `.claude/modules/apps/ftp.md`, entry "FTP (17.2)": the library, its own URL parser, listing formats, absolute URL paths.
- Layout as `sdk/http/` (`modules/apps/http.md`): flat headers in `sdk/ftp/`, included as `"ftp_url.h"` etc.; add `-I $(ACE_SDK)/ftp` to the include list at `sdk/ace.mk:40` and `-I "${ACE_SDK}/ftp"` at `sdk/ace-program.cmake:54`; add `$(ACE_SDK)/ftp/*.h` to the header list at `sdk/ace.mk:124`. The recipe `ACE_FTP` is added by 17.2a2 (when there is something to link).
- `ftp_url.h`:
  ```c
  #define FTP_PORT 21
  typedef struct {
      char host[256];   // a name, an IPv4 address, or an IPv6 one without its brackets
      int port;         // FTP_PORT when the URL has none
      char user[64];    // "" = anonymous; percent-decoded
      char pass[128];   // "" = none given; percent-decoded
      char path[512];   // percent-decoded, always starts with '/' ("/" for none)
      bool dir;         // the path is empty or ends in '/'
  } ftp_url_t;
  // "ftp://[user[:pass]@]host[:port][/path]", scheme case-insensitive; a ";type=X" suffix is
  // refused. 0, or -1 with errno EINVAL (not ftp://, empty host, bad port, bad %XX, a decoded
  // NUL, CR or LF) or ENAMETOOLONG (a field does not fit).
  int ftp_url_parse(const char *text, ftp_url_t *u);
  // Back to text, the password left out, the port only when not 21, the path re-encoded
  // (space, %, control bytes and non-ASCII as %XX). 0, or -1 (ENAMETOOLONG).
  int ftp_url_format(const ftp_url_t *u, char *out, size_t size);
  ```
- `ftp_reply.h` (feed bytes, get whole replies; RFC 959 section 4.2):
  ```c
  #define FTP_REPLY_MAX 2048                 // text kept per reply; the rest is dropped
  typedef struct {
      int code;                              // 100-599
      char text[FTP_REPLY_MAX];              // the lines' text, codes and dashes removed, joined by '\n'
      // private: the line being assembled, multi-line state
  } ftp_reply;
  void ftp_reply_init(ftp_reply *r);
  // Consume up to len bytes; returns how many were used. *done = true when a whole reply
  // is in r (the rest of buf is the next reply's). -1 with errno EPROTO for a line that
  // doesn't start with three digits (multi-line inner lines excepted) or a code outside 100-599.
  int ftp_reply_feed(ftp_reply *r, const char *buf, size_t len, bool *done);
  // "229 Entering Extended Passive Mode (|||6446|)" -> 6446; -1 (EPROTO) if malformed.
  int ftp_parse_epsv(const char *text);
  // "227 Entering Passive Mode (h1,h2,h3,h4,p1,p2)" -> the port (p1*256+p2); the address is
  // ignored (DECISIONS). -1 (EPROTO) if malformed, a number over 255, or port 0.
  int ftp_parse_pasv(const char *text);
  // FEAT's reply text: bit flags of what the session uses.
  enum { FTP_FEAT_MLSD = 1, FTP_FEAT_UTF8 = 2, FTP_FEAT_SIZE = 4, FTP_FEAT_EPSV = 8 };
  unsigned ftp_parse_feat(const char *text);
  ```
  Line ends: CRLF, a bare LF accepted. A multi-line reply is `123-...` up to a line starting `123 ` (same code then a space). Lines over the buffer are cut, not an error.
- `ftp_list.h`:
  ```c
  typedef enum { FTP_FILE, FTP_DIR, FTP_LINK, FTP_OTHER } ftp_type;
  typedef struct {
      char *name;       // malloc'd, as the server sent it (UTF-8 or bytes)
      ftp_type type;
      int64_t size;     // -1: unknown
      time_t mtime;     // UTC; 0: unknown
  } ftp_entry;
  // One line of a listing into e (name malloc'd). 1 = an entry, 0 = a line to skip silently
  // (MLSD "cdir"/"pdir", LIST "total N", ".", ".."), -1 = a line that matches no format
  // (counted by the caller). ENOMEM is -1 with errno ENOMEM.
  int ftp_list_parse_mlsd(const char *line, ftp_entry *e);
  int ftp_list_parse_line(const char *line, time_t now, ftp_entry *e);   // LIST: Unix, then DOS
  void ftp_entries_free(ftp_entry *v, int n);
  ```
  MLSD (RFC 3659): `fact=value;...; name`, facts case-insensitive; `type=file|dir|cdir|pdir|OS.unix=slink...` (slink: FTP_LINK); `size`/`sizd`; `modify=YYYYMMDDHHMMSS[.sss]` (UTC). Unix LIST: `drwxr-xr-x 2 u g 4096 Dec 17 10:04 name` and the year form `Dec 17  2025`; a date without a year takes `now`'s year, or the year before when that would be more than a day in the future; times are taken as UTC (servers mostly list in UTC; noted in the doc page); `l` lines: the name is the part before ` -> `. Owner/group may be missing (some servers): accept 4-column forms by finding the month token. Names with spaces keep them. DOS/IIS: `12-17-26  10:04AM  <DIR>  name` and `12-17-26  10:04AM  1234 name` (two-digit years: 70-99 = 19xx).

## Steps
1. `sdk/ftp/ftp_url.[ch]`, `ftp_reply.[ch]`, `ftp_list.[ch]` as above (each header starts with a one-line purpose comment, as `sdk/http/url.h`).
2. Include paths and the header list in `sdk/ace.mk` and `sdk/ace-program.cmake` (lines above).
3. Host tests `sdk/ftp/test/test_ftp_parse.c`; entry in `test/host.mk` next to `test_url` (`:333`), flags `-I ../sdk/ftp`.
4. Code map: fill the `## Code map` of `.claude/modules/apps/ftp.md` (the three pairs and the test). Add a row to `.claude/design.md`'s module index next to the SDK HTTP library: `[FTP](modules/apps/ftp.md) | sdk/ftp/ (the FTP client library), the programs ftp and ftpwin`.
5. Docs: no page yet (17.2a2 writes `doc/developer/ftp.md` once the API is whole).

## Tests (`test_ftp_parse.c`)
- URL: plain host; port; user only; user:pass with `%40` in the password; IPv6 `[::1]:2121`; no path, `/`, `/pub/` (dir), `/pub/a b` via `%20`; scheme `FTP://`; refused: `http://`, `ftp://`, `ftp://h:0`, `ftp://h:70000`, `%zz`, `%00`, `%0d`, `;type=a`, a 300-byte host (ENAMETOOLONG). Format round-trips without the password, `:21` dropped.
- Replies: one line; CRLF and LF; a multi-line reply with an inner line starting with other digits (`211-Features:` ... ` MLSD` ... `211 End`); a reply split across feeds at every byte; two replies in one buffer (`*done` after the first, the remaining bytes count); a 5000-byte line cut to the buffer, not an error; garbage `hello` -> EPROTO; code 700 -> EPROTO.
- EPSV: good; other delimiter (`(!!!21!)`); malformed -> -1. PASV: good; without parentheses (`227 =1,2,3,4,5,6`, some servers); a 256 -> -1; port 0 -> -1.
- FEAT: MLSD with facts (` MLST type*;size*;modify*;`), ` UTF8`, ` SIZE`, ` EPSV`, lower case.
- MLSD: a file with size and modify; a dir; cdir/pdir skipped; slink; facts in another order and case; a name with spaces and a `;` in it; missing size -> -1; garbage (no `; `) -> -1.
- LIST Unix: file, dir, link with target, year form, no-year form with `now` on Jan 2 and the line dated Dec 31 (last year), 4-column form, name with spaces, `total 12` skipped, `.`/`..` skipped, a device line `crw-...` -> FTP_OTHER. DOS: dir, file, AM/PM, a year 99 -> 1999. Garbage -> -1.

## Open
- Times in LIST taken as UTC (provisional; OPEN_QUESTIONS "FTP (17.2)").
