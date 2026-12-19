# Plan: SFTP in `sshd` (14.12d, 14.12e)

## Goal
Make `sftp ace` and `scp file ace:/sd/` from the PC work. Modern OpenSSH `scp` speaks SFTP, so one subsystem covers both.
- 14.12d: an I/O-free SFTP v3 engine, host-tested.
- 14.12e: wire it into `sshd`, then board-test with the Pi's stock `sftp` and `scp`.

Needs 14.12c (plan `sshd.md`).

## Decisions
See networking.md "SSH server (14.12) planned" (`.claude/modules/kernel/networking.md`, Decisions). What the code needs beyond it:
- Protocol: draft-ietf-secsh-filexfer-02 (version 3), as OpenSSH's `sftp-server` speaks it.
  - Packets: uint32 length, byte type, uint32 id (except INIT/VERSION), then fields.
  - Packet size limit: 256 KB for incoming packets (OpenSSH's limit); anything larger ends the session.
  - READ answers at most 32 KB per request.
- VERSION answer: version 3, plus the extension `posix-rename@openssh.com` "1". No other extensions.
- Requests and answers:

  | Request | Answer |
  |---|---|
  | OPEN (pflags READ/WRITE/APPEND/CREAT/TRUNC/EXCL) | HANDLE |
  | CLOSE | STATUS |
  | READ | DATA, or STATUS EOF |
  | WRITE | STATUS |
  | STAT, LSTAT (the same on our FS), FSTAT | ATTRS |
  | SETSTAT, FSETSTAT | STATUS OK, attributes ignored (times and permissions don't exist on FAT) |
  | OPENDIR | HANDLE |
  | READDIR | NAME, a batch of up to 32 entries, then STATUS EOF |
  | REMOVE, MKDIR, RMDIR | STATUS |
  | REALPATH | NAME, one entry: canonical path, `.` and `..` resolved, relative paths taken from `/sd/home` (or `$HOME`) |
  | RENAME | fails if the target exists, as v3 says |
  | EXTENDED `posix-rename@openssh.com` | overwrites |
  | anything else (READLINK, SYMLINK, other EXTENDED) | STATUS OP_UNSUPPORTED |

- Attrs:
  - size
  - permissions: `S_IFDIR|0755` for folders, `S_IFREG|0644` for files; `/sys` entries without the write bits
  - atime and mtime: both the file's mtime
  - no uid/gid
  - READDIR's longname: `ls -l` style, e.g. `-rw-r--r--   1 ace ace  1234 Dec 19 10:00 name`; clients print it.
- Tree (httpd's rules, `doc/user/apps/shell/httpd.md`):
  - `/` is a folder that lists `sd` and `sys`.
  - Writes under `/sys` or to `/` itself → PERMISSION_DENIED with the message `/sys is read-only`.
  - Removing or renaming `/sd` → PERMISSION_DENIED.
- errno → status:
  - ENOENT → NO_SUCH_FILE
  - EACCES, EPERM, EROFS → PERMISSION_DENIED
  - EOF → EOF
  - anything else → FAILURE with `strerror` as the message
- Handles: at most 8 per session (file or folder); a 9th → FAILURE "too many open handles". Handle strings are 4-byte indexes.
- Writes go straight to the file. Unlike httpd, there is no `.part` file: SFTP clients write at offsets, so the file is the target. A WRITE at an offset past the end extends the file, as `lseek` does.
- Placement: the engine is pure apart from the file calls, which go through a small table of function pointers (`open`, `read`, `pwrite` or `lseek`+`write`, `stat`, `opendir` ...). The host test can then run it on a temp folder with the real POSIX calls. It runs inside `sshd`'s poll loop. One request is handled at a time, with blocking file I/O; a slow SD card stalls the other sessions for the length of one 32 KB read or write, which is acceptable.

## 14.12d SFTP engine (M/L)
1. `programs/sh/sshd/sftp.[ch]`:
   - `sftp_t *sftp_new(const sftp_fs_t *fs, const char *home)`
   - `sftp_free` (closes every handle)
   - `int sftp_feed(sftp_t *, const uint8_t *, size_t)`: -1 when the stream is broken
   - `size_t sftp_output(sftp_t *, const uint8_t **)` and `sftp_output_done`

   Bound the output: when more than 64 KB of answers are waiting, `sftp_feed` stops consuming. It returns how many bytes it took, and the caller keeps the rest until the output drains. That way, a client pipelining 64 READs of 32 KB doesn't buy 2 MB of buffer.
2. The path helpers (canonical path, `/sys` and `/` checks, joining with home) go in `sftp_path.[ch]`. They are pure and host-tested on their own.
3. Host test `programs/sh/sshd/test/test_sftp.c` (in `test/host.mk`). It runs on a temp folder mounted as the tree's `/sd` (the `fs` table maps `/sd/...` to the temp folder, and `/sys` to a read-only fixture folder):
   - INIT → VERSION 3 with `posix-rename@openssh.com`
   - REALPATH of `.` gives `/sd/home`; `..` collapses; `/sd/../sys` gives `/sys`
   - OPEN, then WRITE at offsets 0 and 32768, then CLOSE; STAT size; READ back in 3 chunks; EOF after the end
   - OPENDIR `/`: `sd` and `sys`. OPENDIR of a folder with 70 files: 3 NAME batches, then EOF. The longname format.
   - REMOVE, MKDIR, RMDIR (a non-empty folder → FAILURE); RENAME onto an existing file → FAILURE; `posix-rename` onto an existing file → OK
   - `/sys` write, mkdir and remove → PERMISSION_DENIED; RENAME of `/sd` → PERMISSION_DENIED
   - 9 handles → the 9th fails; CLOSE of a bad handle → FAILURE
   - an unknown request type → OP_UNSUPPORTED with the same id
   - packets split across feeds (1-byte chunks); an oversized length → -1
   - output back-pressure: 64 READs queued, then the feed stops taking bytes until the output drains
4. Code map in `networking.md` ("SSH server" section).

## 14.12e SFTP in `sshd` (S/M)
1. `sshd.c`: on `SSHD_EV_SUBSYSTEM` with name `sftp`, answer ok and create an `sftp_t` for the session in place of a child process. Channel data goes to `sftp_feed`, and `sftp_output` goes out through `sshd_send` while it takes bytes. Client EOF → send EOF, `exit-status` 0, CLOSE. Any other subsystem → refused. Log the session as "sftp", and log each REMOVE, RENAME, MKDIR and RMDIR as one line (with the path) at the module boundary.
2. Board test, added to `test_sshd.py`. The "sftp refused" check from 14.12c is replaced by:
   - `scp` a 300 KB random file to `/sd/tmp-sftp/`, back to the Pi, and compare with `cmp`
   - `sftp -b batch`: `ls /`, `mkdir`, `put`, `rename`, `rm`, `rmdir`; check the output
   - `put` to `/sys/x` fails with "Permission denied"
   - `scp -r` of a folder with 3 files
   - transfer speed: log the KB/s of the 300 KB copy (no threshold; 16.56 showed 130-450 KB/s for FTP)
3. `doc/user/apps/shell/sshd.md`: a "File transfer" section (scp and sftp examples, the `/sys` rule, no symlinks, no permissions or times kept). In `doc/user/apps/shell/httpd.md` and `ftp.md`, where they mention copying from the PC, add one line naming `scp` as another way.
4. COVERAGE: the new checks in `test_sshd.py`.

## Open
- Whether `ls -l`'s date in longname should use the clock's zone (`clock.utc_offset`, 16.51) or UTC: use the local time as `ls` does; adjust if they disagree.
- OpenSSH `scp` preserves nothing without `-p`; with `-p` it sends SETSTAT times, which we ignore (documented).
