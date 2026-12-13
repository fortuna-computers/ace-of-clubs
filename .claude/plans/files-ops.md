# Plan: 9.9b File manager: file-operations core (`programs/files/`, pure C)

## Goal
The file manager's logic with no UI: path rules, the open table, and a
stepwise copy/move/delete engine that the program (9.9c, 9.9d) drives from a
timer. Plain POSIX C, host-tested on a temp folder. One layer, one tested
commit. Effort M.

This task starts the module's code: fill the Code map in
`.claude/modules/apps/files.md` with the files below (step 5).

## Decisions
See `modules/apps/files.md`, Decisions, "File manager (9.9)". What the code
needs beyond it:

```c
// files_path.h: pure string rules (no file system calls).
// The volume of an absolute path: its first component ("/sd/a/b" -> "sd");
// "" for "/". Writes into out (size n); -1 ENAMETOOLONG.
int fp_volume(const char *path, char *out, size_t n);
bool fp_same_volume(const char *a, const char *b);
bool fp_read_only(const char *path);        // "/" or under "/sys"
bool fp_inside(const char *dir, const char *path);  // path is dir or below it
bool fp_valid_name(const char *name);       // not "", ".", "..", no '/', <= NAME_MAX
int fp_join(char *out, size_t n, const char *dir, const char *name);   // -1 ENAMETOOLONG
int fp_parent(char *out, size_t n, const char *path);                  // "/" stays "/"
// "name" if free in dir per exists(), else "Copy of name", then
// "Copy (2) of name", ... up to 99; -1 EEXIST past that.
int fp_copy_name(char *out, size_t n, const char *dir, const char *name,
                 bool (*exists)(const char *path));

// files_open.h: which program opens a file. head = the file's first bytes
// (up to 512; n may be 0 for an empty file).
typedef enum { FO_NOTEPAD, FO_TERM, FO_HEXEDIT } fo_opener;
fo_opener fo_open_with(const char *name, const unsigned char *head, size_t n);
const char *fo_opener_path(fo_opener o);    // "/sys/notepad", "/sys/term", "/sys/hexedit"

// files_ops.h: one job = one Paste, drop or Delete over a list of sources.
typedef enum { FJ_COPY, FJ_MOVE_RENAME, FJ_MOVE_COPY, FJ_DELETE } fj_kind;
typedef enum { FJ_MORE, FJ_DONE, FJ_ASK, FJ_FAILED, FJ_CANCELLED } fj_state;
typedef enum { FJ_REPLACE, FJ_SKIP, FJ_STOP } fj_reply;
typedef struct fj_job fj_job;
// srcs: absolute paths (copied); dest: the folder (NULL for FJ_DELETE).
// NULL and errno: EINVAL (bad kind, no sources, dest missing for a copy/move),
// ENOMEM.
fj_job *fj_new(fj_kind kind, const char *const *srcs, int n, const char *dest);
fj_state fj_step(fj_job *j);                // at most FJ_STEP bytes of work
const char *fj_clash(const fj_job *j);      // FJ_ASK: the destination that exists
void fj_answer(fj_job *j, fj_reply r);      // after FJ_ASK
void fj_cancel(fj_job *j);                  // next step: clean up, FJ_CANCELLED
// Progress: bytes done / total (total known after the scan phase, 0 before),
// the path being worked on. FJ_FAILED: the errno and the path that failed.
void fj_progress(const fj_job *j, long long *done, long long *total, const char **current);
int fj_error(const fj_job *j, const char **path);
void fj_free(fj_job *j);
#define FJ_STEP 4096
```

- **Phases:** scan (walk the sources, count bytes and entries; a few
  directory entries per step), then work. Delete has a scan too (the bar
  counts entries for it: one "byte" per entry).
- **Few fds:** a process has 16 fds (`du`/`rm -r` stop at 13 levels,
  OPEN_QUESTIONS). The walk must never hold a `DIR *` across steps: read a
  folder's names into memory, `closedir`, then push them on an explicit stack
  (heap, no recursion). At most two fds open at a time (source and destination
  file), kept open across steps while one file is being copied.
- **Copy into the same folder** (dest == a source's parent): the destination
  name comes from `fp_copy_name`, no FJ_ASK. Otherwise an existing destination
  -> FJ_ASK; FJ_REPLACE on a file overwrites it; on a folder merges into it
  (files inside ask again); FJ_SKIP skips that source item; FJ_STOP ends as
  FJ_CANCELLED.
- **A source folder into itself** (`fp_inside(src, dest)`): FJ_FAILED with
  EINVAL at `fj_new`'s first step, nothing done.
- **FJ_MOVE_RENAME:** `rename()` per source (after the clash check, since
  `rename` replaces silently); `EXDEV` -> that source falls back to copy then
  delete. **FJ_MOVE_COPY:** copy the item, then delete it (a folder: deleted
  only once all its copies succeeded). The program picks the kind with
  `fp_same_volume`.
- **Cancel / failure mid-file:** close and `unlink` the partial destination
  file; finished files stay.
- Copied files keep their bytes only (no times or modes: FAT has little).

## Steps
1. `programs/files/files_path.c/.h`, `files_open.c/.h`, `files_ops.c/.h`.
   No `main` yet (9.9c adds `files.c`); don't add the program to the ROM build
   in this task unless a `main` is needed to build: it isn't.
2. Host tests `programs/files/test/test_files.c`; a `test_files` rule in
   `kernel/Makefile`'s host test list, like `test_ping`'s
   (`kernel/Makefile:219`).
3. `.claude/modules/apps/files.md`: the Code map (the three pairs and the test).
4. `.claude/design.md` module index: a "File manager" row is added by this
   plan's PLAN session already; nothing to do unless it's missing.
No `doc/` page yet (9.9c writes the user page).

## Tests (host, temp folder from `mkdtemp`)
- `fp_*`: volume of "/", "/sd", "/sd/a"; same volume; read-only "/", "/sys",
  "/sys/x", not "/sysx", not "/sd"; `fp_inside("/sd/a", "/sd/a/b")` true,
  `("/sd/a", "/sd/ab")` false, equal true; valid names incl. 255/256 bytes;
  join with "/" and with a trailing-slash-free dir; parent of "/sd" is "/";
  copy names: free, "Copy of", "Copy (2) of", 99 taken -> EEXIST.
- `fo_open_with`: each listed extension (case-insensitive: `README.MD`),
  ELF magic beats an extension, a NUL in the head -> hexedit, empty file ->
  notepad, no extension and text -> notepad.
- Copy: one file (content equal); a tree three levels deep with an empty folder;
  into its own folder -> "Copy of"; a 10 KB file takes 3 steps of
  FJ_MORE before FJ_DONE in the work phase; progress totals match.
- Clash: FJ_ASK names the path; SKIP leaves the old file; REPLACE overwrites;
  STOP -> FJ_CANCELLED; folder merge asks per clashing file.
- Move rename: file and folder; clash ask before rename.
- Move copy: the source gone after, content at the destination; a failure in a
  folder's copy (destination made read-only with `chmod`, host only) keeps the
  source folder.
- Delete: file, deep tree, empty folder.
- Folder into itself / its subfolder: FJ_FAILED EINVAL, nothing changed.
- Cancel during a big file's copy: the partial file is gone.
- Missing source: FJ_FAILED ENOENT naming it.
- fds: after a 20-level deep copy, the count of open fds (`/proc/self/fd` on
  the host) is back to the start; during it, never above start + 2.

`make test` must pass. No board test in this task (no program yet).

## Open
- "Yes to all": not offered (OPEN_QUESTIONS "File manager (9.9)").
