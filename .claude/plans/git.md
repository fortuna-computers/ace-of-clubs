# Plan: Git client (14.24a-d)

Goal: a `git` command on the Ace (clone, status, add, commit, log, diff,
fetch, pull, push, ...) built from libgit2 and its `lg2` example front-end,
working on the SD card over HTTPS.

The decisions and their reasons: module file `.claude/modules/apps/git.md`,
entry "Git client (14.24)". Read it first. This plan lists only what the code
needs beyond it.

Four subtasks, each one tested commit, in order. **14.24b ended with a stop; Andre cleared it 2026-12-15: c and d go ahead.**

## Background to read

- `.claude/modules/kernel/syscalls.md`, "Adding a symbol" (how an export is
  added: `sdk/symbols.txt`, newlib's vs the kernel's version, the doc page).
- `sdk/zlib/README.ace` and the zlib lines of `sdk/ace.mk:68`,
  `sdk/ace-program.cmake:80` and `kernel/main/rom.cmake` (around lines 48 and
  103): the pattern for a vendored library compiled into a program
  (`ACE_ZLIB`, `program_cflags_<name> -w`, `program_sources_<name>`).
- `doc/developer/ace/ace-tls.md` (`ace_tls_start` turns a connected socket fd
  into a TLS one; `read`/`write` then go through TLS) and
  `doc/developer/posix/socket.md`, `netdb.md`.
- `doc/internals/processes.md` (no `fork`; 16 fds per process) and
  `doc/internals/memory.md` (programs' code and heap in PSRAM).

## 14.24a: ABI additions (kernel; Effort S) — DONE: exported only `fsync`, `realpath`, `qsort_r` (libgit2 v1.9.7 calls no others; `qsort_r` is the GNU one, so 14.24b must make libgit2 pick `GIT_QSORT_GNU` and define `_GNU_SOURCE`)

Before starting, download the libgit2 release chosen for 14.24b (the newest
release, 1.9.x or later, from its GitHub releases; check its sha256 against
the one GitHub shows) into the scratchpad, and grep it to confirm which of
the following it really calls in the files 14.24b will compile. Export only
those (libgit2 may carry its own `qsort_r` fallback, for example). Record
anything else it lacks, for 14.24b's shims.

1. **newlib's, passed through** (bare lines in `sdk/symbols.txt`): `sscanf`,
   `strtok_r`, `memmem`, `strtoull`, `qsort_r` (check the signature newlib
   exports: GNU `(base, n, size, cmp(a, b, arg), arg)` vs BSD; export the GNU
   one, under the name `qsort_r`).
2. **The kernel's** (they touch files or paths, so they go through the
   kernel's tracked fds and path resolution):
   - `fsync(fd)`: FatFs `f_sync` on the file under the fd. `EINVAL` for an fd
     that is not a file (pipe, terminal), as POSIX says.
   - `realpath(path, resolved)`: the kernel's path resolution (current
     directory, `.`, `..`, the mount points), then `stat` to fail with
     `ENOENT` like POSIX. Supports `resolved == NULL` (malloc'd result,
     owned by the process like any `malloc`).
   - `mkstemp(template)`: replace the `XXXXXX` and `open(O_CREAT|O_EXCL|O_RDWR)`
     through the kernel's `open`, retrying on `EEXIST` (up to a fixed count,
     then `EEXIST`).
3. Tests: checks in `programs/tests/fdtest` for `fsync` (file: 0; pipe:
   `EINVAL`), `realpath` (relative, `..`, a missing file: `ENOENT`, NULL
   buffer) and `mkstemp` (two calls give two different files, both exist,
   bad template: `EINVAL`). One call each of the pure functions, so a
   missing export fails the build.
4. Docs: `doc/developer/posix/stdio.md` (`sscanf`), `string.md` (`strtok_r`,
   `memmem`), `stdlib.md` (`strtoull`, `qsort_r`, `mkstemp`, `realpath`),
   `unistd.md` (`fsync`). Remove "sscanf/strtok" from STATUS's "Docs to
   finish" ABI line if they are now there.

## 14.24b: vendor libgit2, first offline `git` (Effort M; ends in a STOP) — DONE (stop reported to Andre): pcre2 is `deps/pcre2` in 1.9.7; libgit2 always needs a SHA-256 backend (builtin rfc6234; SHA-256 repos stay off); `sscanf` exported (lg2 blame); `general` dropped; `utimes` must fail on a missing file (object freshen). Andre cleared the stop on 2026-12-15 (he tests 14.24b later): 14.24c may start

1. **Vendor** into `sdk/libgit2/`, upstream files unchanged: `include/`,
   `src/libgit2/` (with `transports/`, `streams/`), `src/util/` (unix files,
   `hash/` collision-detect SHA-1 and the builtin hash backend only),
   `deps/llhttp`, `deps/pcre`, `deps/xdiff`, `COPYING`. Left out: tests,
   `deps/zlib` (we use `ACE_ZLIB`), `deps/ntlmclient`, `deps/winhttp`, the
   win32 files, docs, CI, the CMake files (except as reference). Also copy
   `examples/` (the `lg2` sources) to `programs/sh/git/`, unchanged except
   where 14.24b-d must change them (each changed spot gets a comment
   `/* ace: ... */`). `README.ace` (ours): version, URL, sha256, the
   copied/left-out lists, how to update, as `sdk/zlib/README.ace`.
2. **Our glue in `sdk/libgit2/ace/`:**
   - `git2_features.h` and the experimental header, hand-written in place of
     CMake's generated ones: `GIT_THREADS` off, no `GIT_USE_*` mmap/nsec
     options that we can't back, `GIT_SHA1_COLLISIONDETECT`, no SHA-256,
     `GIT_REGEX_BUILTIN`, `GIT_HTTPPARSER_BUILTIN`, no HTTPS backend (14.24c
     registers ours), no SSH, no NTLM/Negotiate, `GIT_IO_POLL` or select as
     available, `NO_MMAP`. Each define gets a one-line comment.
   - `compat.c`/`compat.h`: the shims of the module entry ("Missing C
     functions"), plus whatever the 14.24a grep found. `pread`/`pwrite` as
     save offset + `lseek` + `read`/`write` + restore (single-threaded, so
     safe), `getuid` 0, `getpwuid_r` `ENOENT` (libgit2 then uses `$HOME`),
     `fchmod` no-op returning 0, `futimens` a no-op returning 0 (git's
     index uses file times only for its racy-entry checks; note it in
     README.ace), `timegm` our own. Included with `-include` so upstream
     files stay unchanged.
3. **Build:** `ACE_LIBGIT2` in `sdk/ace.mk` and `sdk/ace-program.cmake` (the
   source lists, the include dirs, `-include ace/compat.h`), plus `ACE_ZLIB`.
   `kernel/main/rom.cmake`: `program_sources_git`, `program_cflags_git -w`,
   `program_stack_size_git 32768` to start (measure the peak with `ps` and
   record it there, as ssh's line asks).
4. **`main`:** `lg2`'s `lg2.c` dispatcher as `git`. Call
   `git_libgit2_init()`, then
   `git_libgit2_opts(GIT_OPT_SET_MWINDOW_FILE_LIMIT, 8)` so open pack files
   stay well under the 16 fds per process.
   This subtask needs only the offline commands working: `init`, `add`,
   `status`, `commit`, `log`, `diff`, `show-index`, `ls-files`. Others may
   build but are not checked yet.
5. **Smoke test on the board** (by hand with `kernel/tools/kshell-drive.sh`,
   on `/sd`): `git init /sd/t`, `cd`, write a file, `git add`, `git commit -m`
   (with `/sd/home/.gitconfig` holding `[user] name/email`), `git status`,
   `git log`, edit + `git diff`. Check `.git/config` for `filemode = false`
   and `symlinks = false` (if not, set them in `init`: module entry "Scope").
   Copy `/sd/t` to the PC (or `git status` the SD card in the PC) and run
   real `git fsck` and `git log` on it: the repo must be valid for real git.
6. **STOP and report to Andre** (Slack `feature done` style, see memory):
   `git`'s size in the ROM, its PSRAM while committing (`ps`), the time of
   each command, the ROM build time added, the shims needed and any libgit2
   feature that had to be turned off. Do not start 14.24c.
7. Code map in the module file (`sdk/libgit2/`, `ace/`, `programs/sh/git/`),
   `doc/developer/libgit2.md` (like `zlib.md`: what is in, the build
   switches, memory, `ACE_LIBGIT2`), `doc/credits.md` (libgit2 GPLv2 with
   linking exception; `lg2` CC0; llhttp MIT; PCRE BSD; xdiff LGPL as libgit2
   ships it; sha1dc MIT).

## 14.24c: network (Effort M) — DONE: TLS stream wraps libgit2's own socket stream; a failed certificate check fails the connect (no callback override); no HTTPS proxy; also `clone --bare`, `ls-remote URL` outside a repo; git stack 48 KB (clone peaks 25.8 KB)

1. **TLS stream** `sdk/libgit2/ace/tls_stream.c`: a `git_stream` whose
   `connect` does `getaddrinfo` + `socket` + `connect` + `ace_tls_start`
   (certificate checked; host name for SNI and verification). `read`/`write`
   are plain `read`/`write` on the fd; `certificate` reports
   valid/invalid from `ace_tls_info` so libgit2's certificate callback sees
   it. Registered with `git_stream_register(GIT_STREAM_TLS, ...)` from an
   `ace_libgit2_init()` that `git`'s main calls after `git_libgit2_init()`.
   Errors are set with `git_error_set` naming the host and the
   `ace_tls_start` message.
   First check: libgit2 with no HTTPS backend still uses a registered TLS
   stream for `https://` (look at `src/libgit2/streams/tls.c` and
   `registry.c`). If it does not, report before working around it.
2. **Credentials** `programs/sh/git/ace_cred.c`: the `lg2` credential
   callback is replaced (one `/* ace: */` spot in `common.c`). Read
   `$HOME/.git-credentials` line by line; parse each as a URL with user and
   password (percent-decoded, as git's store writes them); match scheme +
   host (+ port) and, if the line has a path, a path prefix; the first match
   gives `git_credential_userpass_plaintext_new`. No match: ask
   `Username for 'https://host':` and `Password for 'https://user@host':`
   with echo off (`termios`), once. If libgit2 calls the callback again for
   the same URL (rejected), return an error "authentication failed for
   <url>". Not on a terminal and no match: that same error at once.
3. Commands checked: `clone` (with `--depth N`), `fetch`, `push`,
   `ls-remote`, `remote`, all against a local bare repo on `/sd`
   (`clone --bare`) and against a small public HTTPS repo (pick a tiny one,
   e.g. a repo with a few files; write its URL in the test). Measure clone
   time and PSRAM for it and add them to the doc page.
4. Progress: `lg2`'s progress callbacks, one line redrawn with `\r` on a
   terminal, nothing when stdout is not a terminal (so tests see clean
   output).
5. Code map and `doc/developer/libgit2.md` (the TLS stream) updated.

## 14.24d: pull, the remaining commands, tests and docs (Effort M)

1. **`pull`** `programs/sh/git/pull.c`: `git pull [remote [branch]]`, as
   `fetch` of the upstream of the current branch, then `lg2`'s merge code:
   up to date / fast-forward (move the ref, checkout) / normal merge (merge
   commit with the default message "Merge branch 'X' of <url>"). On
   conflicts: write markers, leave the index with conflicts, print the
   conflicted paths and "fix them, then git add and git commit", exit 1.
   Refuses with a clear message when the working tree has changes the merge
   would touch (as libgit2's checkout reports).
   `git status --porcelain` (or `-s`) must print git's two-letter codes and
   nothing else (the IDE, 14.24e, reads it), and `git commit` must exit
   non-zero on failure.
2. Go through each `lg2` command once on the board; fix what breaks on our
   system. A command that can't work is left out of `git help` with a line
   in the doc page.
3. **Board test** `test/board/git.t` (offline, on `/sd`, cleaned up first
   and at the end): init/add/commit/status/log/diff; `clone` of a local bare
   repo; commit + `push` back; a second clone, commit, push; `pull`
   fast-forward in the first; a conflicting change on both sides then
   `pull` (conflict exit 1, markers present), fix, `add`, `commit`, `push`.
   Local remotes never ask for credentials, so those are checked by hand.
   Network check: `clone --depth 1` of the small public HTTPS repo, in the
   battery's network part like `fetch`'s test.
   `COVERAGE.md`: `git.t`'s checks; in "Checks by hand": push to GitHub over
   HTTPS with a token from `.git-credentials`, the prompt when no line
   matches, a wrong token's message.
4. **Docs:** `doc/user/apps/shell/git.md` (commands supported, what differs
   from real git: no SSH remotes, no hooks, no helper programs, credentials
   file only read, FAT's settings, shallow clones recommended, sizes and
   times measured), linked from `doc/README.md`'s shell app list. Code map
   final. Delete this plan file.

## Open

- Whether `lg2`'s merge is complete enough for `pull`'s normal merge (it was
  written as an example); if not, 14.24d may keep `pull` to fast-forward
  only and report the rest to Andre.
- Real-world limits (largest repo that clones) are known only after 14.24c's
  measurements.
