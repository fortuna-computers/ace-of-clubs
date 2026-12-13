# Plan: 9.5e1 IDE core, pure C (`programs/ide/`)

## Goal
The IDE's logic that needs no window, host-tested: the `.project` file, the recent-projects
list, file kind detection and the Lua error scanner. The later tasks (9.5e2-e5) build the
program on it. One layer (plain C + host tests), one tested commit. Effort S. Needs nothing.

## Decisions
See `modules/apps/ide.md`, Decisions, "IDE (9.5)". What the code needs beyond it:

```c
// ide_project.h -- the .project file (key = value lines)
#define IDE_PATH_MAX 256          // bytes, NUL included, as the file dialog
#define IDE_PROJECT_FILE ".project"
typedef struct ide_project {
    char main[IDE_PATH_MAX];      // relative to the project folder; default "main.lua"
    char args[IDE_PATH_MAX];      // passed to the program, split on blanks; default ""
    char **tabs; int ntabs;       // relative paths, in order
    int active;                   // index into tabs, -1 none
    char **expanded; int nexpanded;  // relative folder paths open in the tree
    char **extra; int nextra;     // lines kept as they were: unknown keys, comments, blanks
} ide_project;
void ide_project_init(ide_project *p);            // the defaults
void ide_project_free(ide_project *p);
// Parse text (not NUL-terminated, len bytes) over the defaults. Bad lines are kept in extra
// and reported on stderr ("<where>:<line>: ..."); returns 0, or -1 ENOMEM.
int ide_project_parse(ide_project *p, const char *text, size_t len, const char *where);
// The file's text (malloc'd, NUL-terminated): main, args, tab..., active, expanded..., then
// the extra lines. NULL ENOMEM.
char *ide_project_format(const ide_project *p);
int ide_project_add_tab(ide_project *p, const char *rel);   // and _add_expanded

// ide_recent.h -- the last 8 projects, newest first
#define IDE_RECENT_MAX 8
typedef struct { char path[IDE_RECENT_MAX][IDE_PATH_MAX]; int n; } ide_recent;
void ide_recent_push(ide_recent *r, const char *path);     // to the front, no duplicates
void ide_recent_remove(ide_recent *r, const char *path);
// Load and save through callbacks (the program passes ace_config_get/_set/_unset on
// section "ide", keys recent1..recent8), so the tests need no config file.
typedef struct {
    int (*get)(const char *key, char *buf, size_t n, void *user);  // 0 found, -1 not
    int (*set)(const char *key, const char *value, void *user);    // value NULL: unset
    void *user;
} ide_recent_ops;
int ide_recent_load(ide_recent *r, const ide_recent_ops *ops);
int ide_recent_save(const ide_recent *r, const ide_recent_ops *ops);

// ide_kind.h -- what a file opens in
typedef enum { IDE_KIND_LUA, IDE_KIND_C, IDE_KIND_MARKDOWN, IDE_KIND_TEXT, IDE_KIND_BINARY } ide_kind;
#define IDE_KIND_HEAD 4096        // bytes of the file the caller reads for the check
ide_kind ide_file_kind(const char *name, const void *head, size_t n);

// ide_errscan.h -- find "file.lua:N:" in a run's output, fed in chunks
typedef struct ide_errscan ide_errscan;   // opaque; ide_errscan_new/_free/_reset
void ide_errscan_feed(ide_errscan *s, const void *bytes, size_t n);
// The location found so far: 1 and path (as written) + line, 0 none.
int ide_errscan_result(const ide_errscan *s, const char **path, int *line);
```

Rules:
- `.project`: `key = value`, blanks around `=` and at both ends trimmed; `#` lines, blank
  lines and unknown keys go to `extra` (kept in order, written back after the known keys).
  `main`/`args`/`active` last one wins; `tab`/`expanded` repeat. Paths that are absolute,
  contain a `..` component or don't fit `IDE_PATH_MAX` are dropped with a warning. `active`
  out of range → -1. CRLF accepted.
- Kind: extension case-insensitive: `.lua` LUA; `.c`, `.h` C; `.md`, `.markdown` MARKDOWN;
  then the head: a NUL byte or invalid UTF-8 → BINARY (a sequence cut by the end of the head
  is not invalid; use `ace_utf8_*` from `<ace/utf8.h>` if it validates, else a small local
  check); a `.lua`/`.c`/`.md` file whose head is binary is BINARY too. Empty file: by
  extension, else TEXT.
- Error scanner: strips ANSI escape sequences (`ESC [ ... final byte`); splits on `\n` (a line
  over 512 bytes: the rest ignored); in each line looks for `<path>.lua:<digits>:` where path
  is a run of non-blank chars not starting with `[` (skips `[C]:`, `[string "..."]:`). The
  first match on a line starting with `lua: ` (the interpreter's error line) wins; until one
  is seen, the first match of any line is kept (a traceback line). `reset` clears it for a
  new run.

## Steps
1. `programs/ide/ide_project.[ch]`, `ide_recent.[ch]`, `ide_kind.[ch]`, `ide_errscan.[ch]` as
   above. No `main` yet: the program comes in 9.5e2 (don't add `ide` to `rom.cmake` in this
   task, or add it with a stub `main` that prints "ide: not built yet" and exits 1; prefer
   not adding it).
2. Host test `programs/ide/test/test_ide.c`, wired in `kernel/Makefile`'s `test` target like
   `test_settings` (`kernel/Makefile:277-281`):
   - project: defaults; a full file round trip (parse → format → same text, extra lines
     kept in place after the known keys); blanks and CRLF; repeated main (last wins); bad
     paths dropped (`/abs`, `../x`, `a/../../b`, too long); `active` out of range; empty text.
   - recent: push to front, duplicate moves up, cap at 8 drops the oldest; remove; load skips
     gaps (recent1, recent3); save unsets the keys past n.
   - kind: each extension, upper case `.LUA`, no extension text/binary, NUL in the head,
     invalid UTF-8, a 3-byte sequence cut at byte 4096, empty file, `.md` with NUL → BINARY.
   - errscan: `lua: main.lua:3: attempt to call a nil value` → main.lua 3; the same split
     across two feeds at each byte; a traceback before the `lua:` line (the `lua:` one wins);
     `[C]: in ?` and `[string "x"]:1:` ignored; ANSI-colored output; `./sub/a.lua:12:`;
     a `.lua:` with no digits; over-long line; reset.
3. Module file: `.claude/modules/apps/ide.md` Code map gets the four files and the test.
   Delete this plan; mark 9.5e1 done in `TASKS.md`. No `doc/` page yet (nothing users see).
