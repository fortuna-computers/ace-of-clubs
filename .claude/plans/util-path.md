# 16.26b `<path_util.h>` and `<file_util.h>`: one base name, one normalizer, one file reader

Decision: DECISIONS "Shared helpers (16.26)". Review §9.11 (base_name x6, path normalize x3)
and §10.9 (help/mdview `slurp`). Needs 16.26a (`util-net.md`): the `sdk/util/` library, its
build variables and `doc/developer/util.md` exist.

## Today (checked)
- `base_name` copies (two behaviors for a trailing `/`):
  - returns the whole path when it ends in `/`: `programs/wm/files/files.c:72` (`base_name`),
    `files_job.c:41` (`base`).
  - returns `""` when it ends in `/`: `files_ops.c:128` (`base_of`), `pixed.c:62`,
    `ide_tabs.c:27`, `ide_util.c:216`, `help/help.c:160`, `mdview/mdview.c:106`.
  - notepad's and hexedit's `doc_name` do the same inline; 16.26c replaces those with `ui_doc`.
- Normalizers: `files.c:751` (`absolute_path`), `ide/ide_proj.c:41` (`ide_proj_resolve`, does
  not fold `..`: the review's bug), `ide/ide_util.c:311`. The kernel's
  `ace_path_resolve(cwd, path, out, size)` (`sdk/include/ace/path.h`) already does the whole
  job; help and mdview use it (`help.c:270`, `mdview.c:159`).
- `slurp`: `help/help.c:57`, `mdview/mdview.c:113`, the same function (whole regular file in a
  `malloc`'d NUL-ended buffer; `EISDIR` for a folder).

## Interface
`sdk/util/path_util.[ch]`:
```c
// The last component of path: what follows the last '/'. A path ending in '/' (or one with
// no '/') is returned whole: "/a/b" -> "b", "b" -> "b", "/a/b/" -> "/a/b/", "/" -> "/".
const char *path_base(const char *path);
```
`sdk/util/file_util.[ch]`:
```c
// The whole regular file at path in a malloc'd buffer with a '\0' after the last byte
// (*len: the byte count, may be NULL). max: the largest size accepted (0: no limit).
// NULL with errno: the open/read error, EISDIR (not a regular file), EFBIG (over max),
// ENOMEM.
char *file_read_all(const char *path, size_t max, size_t *len);
```
Build variables `ACE_UTIL_PATH`, `ACE_UTIL_FILE` (as 16.26a's `ACE_UTIL_NET`).

## Steps
1. `path_util.[ch]`, `file_util.[ch]`, host tests `sdk/util/test/test_path_util.c`,
   `test_file_util.c` (blocks in `test/host.mk`).
2. Replace the copies. Where a caller relied on `""` for a trailing `/` (the second group),
   check that it never passes such a path (they name files, not folders: confirm at each call
   site; if one can, keep its behavior with a one-line check there and say so in the commit).
3. Normalizers: `absolute_path` in files and the `ide_util.c:311` one become `getcwd` +
   `ace_path_resolve` (keep their signatures if many callers; otherwise call it directly).
   `ide_proj_resolve` keeps its folder check and calls `ace_path_resolve`, so `..` folds.
4. help and mdview: `file_read_all(path, 0, &len)`.
5. `rom.cmake`: add the variables to files, pixed, ide, help, mdview.
6. `.claude/modules/apps/util.md` Code map: the two files.
7. `make test`, `make board-test BOARD_TEST_ARGS="files pixed ide help mdview"`, then the full
   battery.

## Tests
- Host `test_path_util.c`: `"/a/b"`, `"b"`, `"/a/b/"`, `"/"`, `""` -> `""`, `"/a"` -> `"a"`,
  `"a/b.txt"` -> `"b.txt"`.
- Host `test_file_util.c` (temp files): normal file (bytes and NUL), empty file (len 0, buffer
  `""`), `max` exactly the size passes, size `max + 1` -> `EFBIG`, a folder -> `EISDIR`,
  missing -> `ENOENT`, `len` NULL accepted.
- IDE: a host test for `ide_proj_resolve` with `..` if the IDE has host tests
  (`programs/wm/ide/test/`); else a line in `ide.t` that opens a project as `dir/sub/..`.
- Existing board tests unchanged.

## Docs (DEVELOP updates them in the same commit)
- `doc/developer/util.md`: the two headers.

## Open
- None.
