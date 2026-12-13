# Plan: pixed reads and writes `.fvb.gz` (task 9.10c)

## Goal
pixed opens gzipped FVB files and saves them gzipped when the name ends in `.gz`.
Needs 9.10b (`pixed-app.md`) and 3.15a (`gzip.md`: zlib in `sdk/zlib/`, `ACE_ZLIB`,
and its host build in `make test`).

## Decisions
pixed.md, Decisions, "Gzipped images (9.10c)". What the code needs:

- Only `px_file.c` (`px_load`/`px_save`, `pixed-core.md:52-57`) changes; their
  signatures stay the same.
  - **Load:** `open` + `gzdopen(fd, "rb")`, then `gzread` into a buffer of the raw
    maximum + 1 (9 + 320 * 480 + 1 bytes). Reading more than the maximum gives
    "file is over 640x480" (the same check as today, now after decompressing, since
    the file's size no longer bounds the image). Then `gzclose`; a non-zero result,
    or a `gzerror` code, is the error, and its text goes into `err`
    (e.g. "invalid stored block lengths"). A plain FVB reads unchanged (zlib is
    transparent).
  - **Save:** if the path ends in `.gz`: `open(O_WRONLY|O_CREAT|O_TRUNC)` +
    `gzdopen(fd, "wb6")`, `gzwrite`, then `gzclose` (its error counts). Otherwise
    unchanged.
- **The app** (`programs/pixed/pixed.c`):
  - dialog filter `"FVB images|*.fvb;*.fvb.gz|All files|*"` (`;` lists patterns,
    `ui-file-dialog.md:19`; if 9.2.21 is built differently, follow its doc page);
  - Save As adds `.fvb` only when the name ends in neither `.fvb` nor `.fvb.gz`;
  - the title shows the name as it is (`cat.fvb.gz - Pixel Editor`).
- **File manager:** if 9.9c is in, map `.fvb.gz` -> `/sys/pixed` in its opener table
  (`fo_open_with`), matched before the single suffix `.gz` if that has an entry. If
  9.9c is not in, add one line to `files-app.md`'s plan (or its TASKS row) saying so.
- `pixed` and its host test link `ACE_ZLIB`.

## Steps
1. `px_file.c` as above. Its head comment says why load reads through zlib (plain
   files too).
2. Host tests (pixed's core test file, `make test`):
   - round trip `x.fvb` and `x.fvb.gz`; the `.gz` file starts with `1f 8b`;
   - a gzipped file saved under a plain name (`gzip -c` in the test, or written
     with `gzopen`) still loads;
   - a truncated `.gz` (cut in half) fails with a non-empty `err` and leaves `im`
     untouched;
   - a `.gz` that inflates to more than the maximum is refused;
   - a missing file still gives ENOENT's text.
3. The app's filter, Save As suffix, and the file manager mapping as above.
4. Board, by hand (COVERAGE.md "Checks by hand", the Pixel editor list): save
   `/sd/a.fvb.gz`, then `gunzip -k /sd/a.fvb.gz` and open `/sd/a.fvb`: same image;
   reopen the `.gz` from the dialog.
5. Docs: `doc/user/apps/gui/pixed.md` (open and save `.fvb.gz`: the name decides);
   the file manager's page if step 3 mapped it. `pixed.md` Code map: no new files
   (`px_file.c` description: "+ gzip").
6. `make`, `make test`, then commit. Delete this plan and update the 9.10 row.

## Open
- None.
