# Plan: the OS version: uname() and the About box (18.3.1a, 18.3.1b)

Two tasks, each its own commit. Delete this file with the second.

Decision: `modules/kernel/syscalls.md` "uname (18.3.1)".

## 18.3.1a uname() in the ABI, and the `uname` tool

Facts:
- The version is `set(PROJECT_VER "0.1")` in `kernel/CMakeLists.txt:8-10`, shown in kshell's
  banner through `esp_app_get_description()->version`.
- Adding a symbol: `modules/kernel/syscalls.md` "Adding a symbol". Example of a kernel-side
  standard call: `gethostname` (`sdk/symbols.txt:466` -> `proc_gethostname`,
  `kernel/proc/proc_netdb.c:121`).
- sbase's `uname.c` is in `programs/sbase/` but not in `sbase_tools` (`kernel/main/rom.cmake:322`).

Steps:
1. `sdk/include/sys/utsname.h` (if the SDK has no newlib one; check
   `sdk/include` and the toolchain's newlib first): `struct utsname` with 65-byte fields
   (`sysname nodename release version machine`), `int uname(struct utsname *)`.
2. Kernel: `proc_uname` next to `proc_gethostname`: sysname `Ace of Clubs`, nodename from
   the same source as `gethostname`, release `esp_app_get_description()->version`,
   version `<git short hash> <build date>`, machine `esp32s3`. The hash and date: ESP-IDF
   puts the build date in `esp_app_desc_t.date` (`__DATE__` form, "Dec 20 2026": convert to
   `2026-12-20`) and `PROJECT_VER`; the git hash is not there: add a compile definition
   `ACE_GIT_HASH` from `git rev-parse --short HEAD` in `kernel/main/CMakeLists.txt`
   (`execute_process` at configure time; `-dirty` appended when the tree has changes, so a
   board shows it; "unknown" outside a git tree). Configure-time is enough (`make` reconfigures
   rarely: note it in the comment).
3. `sdk/symbols.txt`: `uname proc_uname` in the unistd/system area. EFAULT for NULL.
4. Port sbase `uname`: add `uname` to `sbase_tools` and fix what its build needs
   (`programs/sbase-port/`). `uname -a` prints the five fields.
5. Tests: a board test line in the sbase/coreutils `.t` file (`uname -s` is
   `Ace of Clubs`, `uname -r` matches `config`... or simply is not empty, `uname -m` is
   `esp32s3`); a host test of the date conversion if it is its own function.
6. Docs: a new `doc/developer/posix/utsname.md` (the fields' values) listed in
   `doc/developer/posix/README.md` and `doc/README.md`; `doc/user/apps/shell/` coreutils
   list gains `uname`; `doc/internals/` build page: where the version comes from and how to
   bump it (`PROJECT_VER`).

## 18.3.1b The About box

Facts: `about()` in `programs/wm/wm/wm_start.c:235-241` shows four lines, the last
`"Card art: David Bellot (LGPL)"`, with the card picture (`upload_about_card`).

Steps:
1. Lines: `Ace of Clubs`, `Version <release> (<version>)` from `uname()` (on failure:
   `Version unknown`, logged), `by Andre Wagner`, the URL. The card-art line goes.
   Keep the card picture (only the credit line was asked to go; the LGPL notice stays in
   the art's source folder and `doc/` credits page if there is one: grep `Bellot` in `doc/`,
   leave those).
2. Check `ABOUT_H` still fits four lines (same count).
3. Board: `wm.t` has About checks? grep `About` in `test/board/`; update the expected text.
4. Docs: `doc/user/apps/gui/` WM / Start menu page if it quotes the About text.
5. Hand check (COVERAGE): About shows the version and no card-art line.
