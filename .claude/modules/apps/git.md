# Git client (`sdk/libgit2/`, `git`; task 14.24)

libgit2 vendored as an SDK library, and the `git` command (`/sys/sh/git`) built
from libgit2's `lg2` example front-end. Behavior: `doc/user/apps/shell/git.md`
and `doc/developer/libgit2.md` (both written by 14.24d/14.24b). Plan:
[`git.md`](../../plans/git.md) (14.24a-d); the IDE's Git menu: [`git-ide.md`](../../plans/git-ide.md) (14.24e, decisions in `ide.md`).

## Code map

- `sdk/libgit2/`: libgit2 1.9.7, upstream files unchanged; what was copied
  and left out, and how to update: `README.ace`.
- `sdk/libgit2/ace/git2_features.h`: the build features (CMake's generated
  header, by hand). `pcre2_config.h`: PCRE2's settings (its `config.h`, renamed:
  that name clashes with `src/libgit2/config.h`).
- `sdk/libgit2/ace/compat.h`, `compat.c`: forced into every file with
  `-include`; declarations newlib leaves out (`lstat`) and the shims
  (`pread`/`pwrite`, `futimens`/`utimes`, `link`, `getuid` & co.,
  `getpwuid_r`, `__assert_func`).
- `ACE_LIBGIT2`, `ACE_LIBGIT2_CFLAGS`: `sdk/ace.mk`, `sdk/ace-program.cmake`;
  `git`'s lines in `kernel/main/rom.cmake`.
- `programs/sh/git/`: libgit2's `examples/` (lg2) as `git`; our changes are
  marked `/* ace: ... */` (`lg2.c`: no `general`, the pack-file limit).
  `general.c` left out.
- `sdk/libgit2/ace/tls_stream.c`, `ace_libgit2.h`: the `https://` stream
  (libgit2's socket stream + `ace_tls_start`), registered by
  `ace_libgit2_init()` (14.24c).
- `programs/sh/git/ace_cred.c`: the credential callback
  (`$HOME/.git-credentials`, else one prompt); lg2's is `#if 0` in
  `common.c`. Also 14.24c: `clone --bare/--depth`, progress only on a
  terminal (`clone.c`, `fetch.c`), `ls-remote URL` outside a repository
  (`requires_repo` 2 in `lg2.c`).
- `programs/sh/git/pull.c` (14.24d, ours): `pull` = fetch + merge of the
  upstream (FETCH_HEAD), fast-forward or a merge commit; conflicts exit 1.
  14.24d's `/* ace: */` changes: `push.c` (current branch, its remote,
  rejected refs fail), `commit.c` (MERGE_HEAD as second parent, refuses
  conflicts, a HEAD error stops), `add.c` (`-A`, errors exit 1), `status.c`
  (`UU`, renames `a -> b`, "Unmerged paths"), `fetch.c` (default `origin`),
  `args.c` (calloc of 0 paths).
- Tests: `test/board/git.t` (offline), `test/board/test_git_net.py` (HTTPS
  `clone --depth 1`, needs Wi-Fi).

## Decisions

- **2026-12-14, Git client (14.24).** Andre's picks:
  - **Port libgit2, not our own git** (C or Lua). It gives real git behavior
    (index, merges, packs) for the least of our own code. The real `git`
    can't run here: it needs `fork` and `mmap`.
  - **Vendored unchanged in `sdk/libgit2/`**, like zlib: our glue (the
    features header, the TLS stream, the compat shims) in
    `sdk/libgit2/ace/`. It is compiled into each program that lists
    `ACE_LIBGIT2`, which keeps it out of the ABI and makes it not a `.so`,
    so 14.9 (shared libraries) is not needed. Build: threads off, `mmap`
    off, SHA-1 collision-detect, SHA-256 off, bundled llhttp and regex, our
    zlib (`ACE_ZLIB`), no SSH (libssh2 would be another library), NTLM and
    Negotiate off.
  - **Front-end: libgit2's `lg2` example (CC0), installed as `git`**, so the
    familiar syntax and most commands come nearly free. We add `pull`
    (fetch + `lg2`'s merge: fast-forward, or a real merge leaving conflict
    markers) and the credential callback.
  - **Network:** HTTPS through a TLS stream registered with
    `git_stream_register`, on our sockets plus `ace_tls_start`, with the
    certificate checked. `http://`, `git://` and local paths also work.
  - **Credentials: git's store format, `$HOME/.git-credentials`**, read
    only (a fixed `credential.helper=store`, no helper programs, which
    would need `fork`). The first line whose scheme and host (and its path,
    if any) match wins. Otherwise one prompt for user and token (not
    echoed), never saved. GitHub takes only tokens over HTTPS. Identity:
    `$HOME/.gitconfig`, read by libgit2 itself.
  - **Missing C functions, a mix:** export newlib's pure functions to all
    programs, and give the kernel real `fsync`, `realpath` and `mkstemp`
    (durability and path resolution must be right: a no-op `fsync` risks a
    corrupt repo on power loss). Shim the rest privately in
    `sdk/libgit2/ace/compat.c` (`pread`/`pwrite`, `futimens`, `fchmod`,
    `getuid`, `getpwuid_r`, `timegm`).
  - **Scope:** small repos and shallow clones (`--depth`). Full clones of
    large repos are not a goal. On FAT, libgit2's own probe at
    init/clone is trusted to set `core.filemode`/`core.symlinks`; we force
    them only if it gets them wrong.
  - **As built (14.24c-d):**
    - The TLS stream wraps libgit2's own socket stream (same lookup, timeouts and errors for http and https) and upgrades the fd in place with `ace_tls_start`. A failed certificate check fails the connect (-1, never `GIT_ECERTIFICATE`): the fd is still plain then, so no certificate callback may accept it. No `wrap()`: HTTPS through an HTTP proxy is not supported.
    - `pull` merges the FETCH_HEAD entry of the upstream branch (message "Merge branch 'X' of <url>"); a conflicted pull exits 1 and a pull refuses while a merge is in progress. `push` sends `refs/heads/B:refs/heads/B` (no upstream-name mapping). `git commit` with nothing new still makes a commit (lg2's behavior kept).
    - git's program stack is 32 KB (HTTPS clone peaks at 25.8 KB). With 48 KB, `git add` wrote objects under garbled names (see OPEN_QUESTIONS "Git").
    - `lg2.c` `requires_repo` 2 = repository optional (`ls-remote URL`).
