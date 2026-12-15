# libgit2

The Git library (`<git2.h>`), version 1.9.7, is in the SDK as `sdk/libgit2/`
(upstream's files, unchanged, with our glue in `sdk/libgit2/ace/`). The API
reference is libgit2's own: <https://libgit2.org/docs/reference/v1.9.7/>.
This page says only what is particular to the system. The `git` command is
built from it.

## Using it

Add `ACE_LIBGIT2` (the library's sources, zlib's included) to the program's
sources and `ACE_LIBGIT2_CFLAGS` (its include paths and settings) to its
compiler flags: `SOURCES` and `CFLAGS` in CMake, a prerequisite and `CFLAGS`
in make. libgit2's sources warn under `-Wall -Wextra`, so build the program
with `-w` too. `--gc-sections` drops what the program does not call.

    # CMake
    ace_program(mygit SOURCES mygit.c ${ACE_LIBGIT2}
                CFLAGS -w ${ACE_LIBGIT2_CFLAGS} STACK_SIZE 32768)

    # make
    build/mygit: CFLAGS += -w $(ACE_LIBGIT2_CFLAGS)
    build/mygit: ACE_STACK_SIZE = 32768
    build/mygit: mygit.c $(ACE_LIBGIT2) $(ACE_DEPS)
    	$(ACE_LINK)

Compiling the library takes about 3 minutes, every time the program is built.

## What is in

| Feature | Here |
|---|---|
| Threads | off: one thread; libgit2's locks do nothing |
| SHA-1 | with collision detection (sha1dc) |
| SHA-256 repositories | off |
| Regular expressions | bundled PCRE2 |
| HTTP parser | bundled llhttp |
| zlib | the SDK's (`ACE_ZLIB`) |
| HTTPS | none yet (a TLS stream comes in task 14.24c) |
| SSH, NTLM, Negotiate | off |
| `mmap` | off: pack windows are read into the heap |

## Notes

- **FAT.** A repository made on the SD card gets `core.filemode = false`,
  `core.symlinks = false` and `core.ignorecase = true`: libgit2 probes the
  file system when it creates the repository. Real git reads such a
  repository as it is (copy it to a PC and `git fsck` passes).
- **File descriptors.** Each pack file libgit2 keeps open uses one of the
  process's 16. Set a limit at the start, as `git` does:
  `git_libgit2_opts(GIT_OPT_SET_MWINDOW_FILE_LIMIT, (size_t)8)`.
- **Home.** `$HOME/.gitconfig` is the global configuration (there is no
  password database; `$HOME` is `/sd/home`).
- **File times** are not set (the kernel cannot): libgit2 uses them only to
  notice files changed within the same second, and then compares contents.
- **Hard links** fail (FAT has none): a clone from a local path copies the
  objects.
- **Memory.** The library is about 1.2 MB of code, loaded into PSRAM with the
  program. `git` peaks near 1.7 MB in all while committing to a small
  repository, and uses about 10 KB of stack.
- **Times on the board**, for a repository of one file: starting `git` takes
  0.6 s (loading the program); then `init` 1.6 s, `add` 0.7 s, `commit` 1.1 to
  1.6 s, `status`, `log` and `diff` 0.2 to 0.5 s.
