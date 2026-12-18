# 17.2h1: shared opener `sdk/util/open_util`

## Goal
Move File Manager's "which program opens this file" logic into the SDK util library so that
`ftpwin` (17.2h2) can use it. Files keeps its current behavior. This is a move plus one new
call; no behavior changes.

## Decisions
- `.claude/modules/apps/ftp.md`, entry "Opening files from ftpwin (17.2h)".
- What the code needs beyond the entry:
  - Header `sdk/util/open_util.h`, one source `sdk/util/open_util.c`, which holds the contents
    of today's `programs/wm/files/files_open.c` (72 lines) and `files_gui.c`. Recipe
    `ACE_UTIL_OPEN` goes in `sdk/ace.mk` and `sdk/ace-program.cmake`, next to `ACE_UTIL_SIZE`
    (`sdk/ace.mk:104`, `sdk/ace-program.cmake:117`).
  - Interface (renames of `fo_*`/`fg_*`, same behavior and comments as `files_open.h` and
    `files_gui.h`):
    ```c
    typedef enum { OPEN_NOTEPAD, OPEN_TERM, OPEN_HEXEDIT, OPEN_PIXED, OPEN_MDVIEW, OPEN_PLAYER, OPEN_SELF } open_opener;
    open_opener open_with(const char *name, const unsigned char *head, size_t n, bool exec, bool gui);
    const char *open_prog(open_opener o);              // NULL for OPEN_SELF
    bool open_is_gui(const char *path, const unsigned char *head, size_t n);
    // Open path in the program the table picks, as File Manager does: read its first 512 bytes,
    // exec = regular file with X_OK, gui only when exec, then posix_spawn(prog, {prog, path})
    // (just {path} for OPEN_SELF) in a new process group (POSIX_SPAWN_SETPGROUP, 0).
    // Returns 0, or an errno: the open() of path failing, or posix_spawn's error. *prog (when
    // not NULL) is set to the program it tried (path itself for OPEN_SELF; NULL when path could
    // not be read). The caller reaps its children and shows the error.
    int open_file(const char *path, const char **prog);
    ```
  - `open_file` is `programs/wm/files/files.c:238-269` (`open_file`) without the error box.
    Files' `open_file` keeps its two messages: "Can't open NAME: error" when the read failed
    (`prog == NULL`), and "Can't open NAME: PROG: error" when the spawn failed.

## Steps
1. Create `sdk/util/open_util.[ch]` from `files_open.[ch]` and `files_gui.[ch]` (renamed as
   above) plus `open_file`. Delete the four `programs/wm/files/` files.
2. Add the recipe `ACE_UTIL_OPEN`. In `kernel/main/rom.cmake:111`, `program_sources_files` gets
   `${ACE_UTIL_OPEN}`.
3. Update `programs/wm/files/files.c`: include `<open_util.h>`, and make `open_file` call the
   new one and keep only its error boxes.
4. Tests: move `test_open` (`programs/wm/files/test/test_files.c:158-193`) and any `fg_is_gui`
   checks to a new `sdk/util/test/test_open_util.c` with the new names. Add the
   `test_open_util` entry in `test/host.mk` (like `test_size_util`, `test/host.mk:654`).
   Remove `files_open.c` and `files_gui.c` from `test_files_SRC` (`test/host.mk:247`). Add one
   `open_file` host test: a path that does not exist returns ENOENT with `*prog == NULL`. Don't
   spawn on the host.
5. `make test` passes. Build the firmware. On the board, open a `.txt` and a `.md` from Files
   (or put it in COVERAGE if TEST.lock is taken).
6. Docs and maps:
   - `doc/developer/util.md`: a row in the table and a `## <open_util.h>` section (what each
     call does, the table, errors). `doc/user/apps/gui/files.md` "Opening" stays as it is.
   - `.claude/modules/apps/util.md` Code map: add `open_util`.
   - `.claude/modules/apps/files.md:10-11`: replace the two lines with a pointer to
     `sdk/util/open_util`.
7. Delete this plan in the same commit.

## Note for 9.26 (imgview)
If 9.26 runs after this task, its Files step edits `sdk/util/open_util.c` and
`test_open_util.c` (`OPEN_PIXED` becomes `OPEN_IMGVIEW`), not `files_open.c`.

## Open
Nothing.
