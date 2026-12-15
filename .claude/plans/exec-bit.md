# 16.7a Executable bit in the kernel

Decision: filesystem.md DECISIONS "Executable bit (16.7)" (the module file
`.claude/modules/kernel/filesystem.md`, `## Decisions`). This task is the kernel side: modes,
`chmod`, `access`, the create mode, `EACCES` on spawn, the ROM disk's bits, and the `chmod` tool (one name in the
ROM's sbase list, needed by the tests). `#!` is 16.7b
(`shebang.md`); the programs (sh, ls, Files, httpd) are 16.7c (`exec-bit-programs.md`).

## Today (checked)
- SD files: `stat()` goes to ESP-IDF's `vfs_fat`, which reports every file `S_IFREG | 0777`
  (`vfs_fat.c` `get_stat_mode`). `proc_stat_full` (`kernel/proc/proc_files.c:463`) passes it on.
- `fstat` on an open SD file: `vfs_stat` (`kernel/file/file_vfs.c:175`) calls `fstat(n->fd)`;
  the node keeps its `path` (`file_vfs.c:22-24`).
- `/sys`: `fill_stat` (`kernel/fs/fs_rom.c:50-60`) gives `S_IFREG | 0444`; `rom_access`
  (`fs_rom.c:189`) only refuses `W_OK`. The image is mapped (`esp_partition_mmap`,
  `fs_rom.c:306`), so `fs_rom_file_t.data` (`kernel/fs/fs_rom_dir.h:17-21`) points at the bytes.
- `proc_access` (`proc_files.c:517`) and `proc_faccessat` (`kernel/proc/proc_paths.c:159`) only
  check existence; `proc_chmod` (`proc_paths.c:204`) checks existence and does nothing; `umask`
  is fixed at 022 (`proc_paths.c:189`).
- `proc_open` passes `mode` down (`proc_files.c:113` -> `proc_open_fd` -> `open_file`).
- Spawn: both `posix_spawn` (`kernel/proc/proc_spawn.c:153`) and init (`kernel/main/main.c:97`)
  go through `proc_spawn_file` (`kernel/proc/proc.c:543`), which calls `loader_load`.
- FatFs drives: `fs.c` mounts each partition as a FatFs drive `"N:"` (`drive_name`,
  `kernel/fs/fs.c:67`) under its VFS path (`/sd`, `/sd2`...).

## Design
1. **`kernel/fs.h`** gets two calls (all paths are full, absolute, already resolved):
   ```c
   // The permission bits of the regular file at full: 0444 or 0644, plus 0111 when it is
   // executable. 0 with *mode set, or -errno. Folders and files outside /sys and the FAT
   // mounts: -ENOTSUP (the caller keeps what stat() said).
   int fs_file_mode(const char *full, mode_t *mode);
   // Set the executable (any of 0111) and writable (any of 0222) bits of full.
   // A FAT folder: 0, nothing changes. /sys: -EROFS. Elsewhere: -ENOTSUP.
   int fs_chmod(const char *full, mode_t mode);
   ```
   On a FAT mount: find the mount by its path prefix (the same table `fs_mounts` walks), build
   `"N:" + rest of the path` and call `f_stat` (`fattrib & AM_SYS` -> 0111, `AM_RDO` -> no 0222)
   or `f_chmod(path, attr, AM_SYS | AM_RDO)`. FatFs errors -> errno with the mapping the file
   already has, or a small one (`FR_NO_FILE`/`FR_NO_PATH` -> `ENOENT`, `FR_WRITE_PROTECTED` ->
   `EROFS`, `FR_DENIED` -> `EACCES`, else `EIO`). On `/sys`: `fs_rom` answers from the table.
2. **ROM disk**: `fs_rom_file_t` gets `bool exec`, set when the table is built (in
   `fs_rom_dir.c`, which is host-tested) from the mapped bytes: starts with `\x7fELF` or `#!`.
   `fill_stat` gives `0555` for those, `0444` for the rest; `rom_access` refuses `X_OK` on a
   non-executable file with `EACCES` (folders pass). No image format change (`mkrom.py`
   untouched): the decision says "set when the firmware is built"; computing it at mount from
   the same bytes gives the same result without bumping `FS_ROM_IMAGE_FORMAT`.
3. **`proc_stat_full`**: after `stat()`, for `S_ISREG`, call `fs_file_mode`; on 0 replace the
   permission bits (`st_mode = S_IFREG | mode`). **`vfs_stat`** does the same with the node's
   path, so `fstat` agrees with `stat`.
4. **`proc_access` / `proc_faccessat`** (make one call the other's helper): after the stat,
   `X_OK` on a regular file without `0111` -> `EACCES`; `W_OK` without `0222` -> `EACCES`
   (`EROFS` on `/sys`, as today). Folders: everything allowed but `W_OK` on `/sys`.
5. **`proc_chmod`**: resolve, then `fs_chmod`; `-ENOTSUP` (the root, `/mq`) -> 0 as today.
   Add **`fchmodat`** (`dirfd`, `AT_FDCWD` or a directory fd; `flags` 0 or
   `AT_SYMLINK_NOFOLLOW`, which changes nothing here) through `resolve_at`
   (`proc_paths.c:38`): sbase's `chmod` calls it (`programs/sbase/chmod.c:18`). New line in
   `sdk/symbols.txt` next to `chmod`, and fix `chmod`'s comment there. `doc/developer/posix/sys-stat.md`
   moves `fchmodat` to Supported. (An ABI addition, so the loader's symbol table grows; check
   whether `ACE_API_VERSION` must change: `grep -rn ACE_API_VERSION sdk/ kernel/` and the
   syscalls.md rule.)
6. **Create mode**: in the open path, when `O_CREAT` actually created the file (it did not exist
   before: stat first, or `O_EXCL` semantics, whichever `open_file` makes simplest) and
   `mode & ~022 & 0111`, call `fs_chmod(full, 0755)` after the open. Only the exec bit: a file
   created `0444` stays writable (FatFs's `f_sync` ORs `AM_ARC` into the entry and keeps
   `AM_SYS`). sbase's `cp` creates with the source's mode (`programs/sbase/libutil/cp.c:120`),
   so `cp prog /sd/x` keeps it executable.
7. **Spawn**: in `proc_spawn_file`, before `loader_load`: `proc_stat_full(path)`; a regular
   file without `0111` -> `-EACCES` (log `spawn %s: not executable (chmod +x)`). A folder:
   `-EACCES` too (Linux). `kernel/proc.h:108` and `loader.h` comments list the new error.
8. **kshell**: its `run`/program start (if it spawns by path: grep `proc_spawn_file` in
   `kernel/kshell/`; today only `proc_spawn.c` and `main.c` call it) follows the same rule; its
   `ls` (`kshell_files.c:66`) may show the bits if it prints modes (check; no change otherwise).

## Steps
1. `fs_rom_dir.[ch]`: `exec` flag + host test in `kernel/fs/test/test_fs_rom.c` (an ELF, a
   `#!` file, a text file, a file shorter than 4 bytes, an empty file).
2. `fs_rom.c`: `fill_stat`, `rom_access`, and the ROM half of `fs_file_mode`/`fs_chmod`.
3. `fs.c` (or a new `fs_attr.c` if `fs.c` grows past ~400 lines): the FAT half.
4. `proc_files.c`, `proc_paths.c`, `file_vfs.c`: stat, fstat, access, chmod, fchmodat, create.
5. `proc.c`: `EACCES` on spawn.
6. `sdk/symbols.txt`, `kernel/loader/symbols.cmake` regenerates (check the build).
7. The `chmod` tool: add `chmod` to `sbase_tools` in `kernel/main/rom.cmake:199` (sbase's
   `programs/sbase/chmod.c`, unchanged; it needs `fchmodat` from step 6). Check it builds with
   the SDK's libutil (`recurse` for `-R`).
8. Tests and docs below; `make test`, then `make board-test`.

## Tests
- Host: `test_fs_rom.c` as in step 1.
- Board, new `test/board/exec.t` (on `/sd`, a scratch folder removed at the end):
  - `cp /sys/sh/echo /sd/t/e; ls -l /sd/t/e` -> `-rwxr-xr-x` (create mode kept by cp).
  - `/sd/t/e hi` prints `hi`; `chmod -x /sd/t/e; ls -l` -> `-rw-r--r--`; `/sd/t/e hi` fails
    (16.7a: sh prints `sh: /sd/t/e: Permission denied`, exit 126 comes with 16.7c; match
    `~ sh: /sd/t/e: .*`, `? *`).
  - `chmod +x`, runs again; `chmod 644` / `chmod 755` / `chmod a-w` (`-r-xr-xr-x`, and `echo x >
    file` fails), `chmod u+w` back.
  - `echo x > /sd/t/new; ls -l` -> `-rw-r--r--`; `test -x /sd/t/new; echo $?` -> 1;
    `test -x /sd/t/e` -> 0; `test -x /sd/t` (folder) -> 0.
  - `ls -l /sys/sh/ls` -> `-r-xr-xr-x`; `ls -l /sys/README` -> `-r--r--r--`;
    `test -w /sys/README; echo $?` -> 1.
  - `chmod +x /sys/README` -> `chmod: chmod /sys/README: Read-only file system` (check
    sbase's exact wording), `? 1`.
  - A file copied over from a PC keeps working: not testable in the battery (COVERAGE "Checks
    by hand": write a file on the PC, check `ls -l` shows no x; set the System attribute on
    Windows with `attrib +s`, check it shows `x`).
- Existing tests: `test/board/sbase.t:217` and `:256` expect `-rwxrwxrwx`; they become
  `-rw-r--r--` (or whatever the file is). Grep `test/board/` for `rwx` again before the run.
- Rerun `fdtest`, `acetest`, `programs.t`, `fs.t`, `tar.t` (tar x calls `chmod`).
- `test/board/` only runs programs from `/sys` today (grep showed no ELF copied to `/sd`), so
  nothing else should break; Lua tests that write scripts and run them with `lua file` are fine.

## Docs (DEVELOP updates them in the same commit)
- `doc/user/apps/posix/sbase.md:47` ("There is no `chmod`..."): `chmod` is there now.
- `doc/user/oddities.md` ("No users, no permissions", "FAT only"): the execute bit is FAT's
  System attribute; `chmod +x` after copying a program from a PC; programs already on the card
  need it once.
- `doc/user/files.md` (if it describes modes) and `doc/internals/filesystems.md`: how the bits
  map to FAT attributes and how `/sys` decides.
- `doc/developer/posix/sys-stat.md` (chmod, fchmodat, umask, stat modes), `unistd.md`
  (`access`), `spawn.md` (`EACCES`), `doc/internals/processes.md` (spawn errors).
- `doc/internals/modules/kernel-fs.md` / `kernel-proc.md` are generated from the headers'
  comments: regenerate them as the docs build says (grep `doc/internals/modules/` README).
- `.claude/COVERAGE.md`: `exec.t`, and the by-hand check above.
- `.claude/modules/kernel/filesystem.md` Code map / Implementation: `fs_file_mode`,
  `fs_chmod`, the ROM `exec` flag.

## Open
- None. If `fs_mounts`'s table does not give the FatFs drive name for a path, add a private
  helper in `fs.c`; don't widen `fs_mount_t`.
