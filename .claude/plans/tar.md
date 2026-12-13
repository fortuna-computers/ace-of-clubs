# Plan: `tar` from sbase, with `-z` (task 3.15b)

## Goal
`/sys/tar` (sbase's) creates, lists and extracts tar archives. With `-z` it does so
through `/sys/gzip` (3.15a, plan `gzip.md`, must be in first).

## Decisions
coreutils.md, Decisions, "gzip, gunzip and tar (3.15)". What the code needs:

- **Options as upstream:** `-c`/`-t`/`-x`, `-f file`, `-z`, `-v`, `-m`, `-C dir`, `-h`.
  `-j`/`-J`/`-Z`/`-a` spawn `bzip2`/`xz`/... and fail because there is no such
  program.
- **The `-z` patch** (`ACE PATCH`, `programs/sbase/tar.c:100-145`; the same pattern
  as `env`/`find`/`xargs`, coreutils.md "sbase ports use `posix_spawnp`"):
  - `comp(fd, tool, flags)`: `pipe(fds)`; file actions `adddup2(fds[0], 0)` and
    `adddup2(fd, 1)`; `posix_spawnp(&pid, tool, &fa, NULL, {tool, flags, NULL},
    environ)`. A spawn error gives `eprintf("spawn %s:", tool)` (errno = the
    returned code). The parent closes `fds[0]` and returns `fds[1]`. The child gets
    only fds 0-2 (doc/developer/posix/spawn.md), so no other fd leaks into it and
    gzip sees EOF when tar closes the write end.
  - `decomp`: the mirror image (`adddup2(fd, 0)`, `adddup2(fds[1], 1)`), returning
    `fds[0]`.
  - Keep the child's pid in a static. Upstream never waits for gzip, so a `tar -czf`
    could exit before gzip has finished writing the file. Before `main` returns
    (with `-z`):
    - when creating, close the archive fd, then `waitpid`;
    - when listing or extracting, read the pipe to EOF first (tar stops at the
      end-of-archive blocks, and gzip may still be writing padding), then close and
      `waitpid`.
    If gzip did not exit 0: `weprintf("%s failed\n", tool)` and exit 1. After an
    `eprintf` (fatal) tar exits without waiting; orphans are freed by the kernel
    (doc/internals/processes.md:14).
- **Missing exports** (seen with `nm -u`; `check_program` lists them, confirm with
  its output): `getuid` (`tar.c:364`) and `link` (hard-link entries, `tar.c:310`)
  are not in `sdk/symbols.txt`. Port-local stubs go in
  `programs/sbase-port/ace_compat.c`, not kernel exports: `getuid()` returns 0 (so
  tar calls `chown`/`lchown`, stubs that succeed); `link()` fails with EPERM (FAT
  has no links, like the kernel's `symlink`). The real list may differ: add only
  what the linker reports, each with a one-line comment.
- **Entries the SD card can't hold** (symlinks, hard links, devices, FIFOs):
  upstream's `eprintf` stops the extraction at that entry with a message naming it
  (`tar.c:310-337`). Keep upstream. OPEN_QUESTIONS "tar stops at a symlink entry
  (3.15b)".
- Owners and modes: chown is a stub; `chmod` (exported) runs as upstream.

## Steps
1. `rom.cmake:121`: add `tar` to `sbase_tools`.
2. Build; read the undefined-symbol report; add the `ace_compat.c` stubs.
3. Patch `comp`/`decomp` and the wait as above, each change marked `ACE PATCH`.
   Keep the patch small and inside those functions plus one call before `main`
   returns.
4. Fixture (made on the PC with GNU tar, checked in):
   `programs/tests/hello.tgz`, holding `hello/a.txt` ("alpha") and
   `hello/sub/b.txt` ("beta"); make it with `tar --format=ustar -czf`, since sbase
   reads ustar. Write the commands in a comment at the top of `tar.t`.
5. Board test `test/board/tar.t` (scratch folder as `sbase.t` uses):
   - `tar -tzf /sys/tests/hello.tgz` lists the three names (GNU-made: interop);
   - `tar -xzf /sys/tests/hello.tgz -C scratch`, then `cat` both files;
   - round trip without `-z`: `tar -cf t.tar dir`, `tar -tf`, extract into another
     folder, then `cmp` each file;
   - round trip with `-z`, then immediately `gunzip -c t.tgz | tar -tf -` (this
     proves tar waited for gzip);
   - `-v` prints the names; `-m` doesn't fail;
   - a 1 MB file inside a `-z` archive survives (`cmp`);
   - `tar -xzf` on a plain (not gzipped) tar works (gzip `-cdf` passes it through);
   - corrupt `.tgz` (`echo junk > bad.tgz; tar -xzf bad.tgz`): exit 1, message
     from gzip or tar;
   - `tar -xf` on a missing file: error naming it, exit 1;
   - `tar -cjf x.tbz dir`: exits non-zero with a "spawn bzip2" message.
6. Docs: the tar row in `doc/user/apps/posix/sbase.md`'s table, with differences:
   `-z` runs `/sys/gzip`, no `-j`/`-J`/`-Z`, extraction stops at symlink, link,
   device or FIFO entries, owners are ignored. `coreutils.md`: the patch list in its
   body (line 16) gets tar, and the "Missing exports" stubs.
   `.claude/COVERAGE.md`: `tar.t`. Remove OPEN_QUESTIONS' entry only if Andre
   decides it.
7. `make`, `make test`, `make board-test BOARD_TEST_ARGS="tar gzip boot"`, then
   commit. Delete this plan and update the 3.15 row.

## Open
- OPEN_QUESTIONS "tar stops at a symlink entry (3.15b)".
