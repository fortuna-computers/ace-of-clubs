# 16.6b ROM disk in its own flash partition

Task 16.6b in `TASKS.md`; needs 16.6a ([`rom-image.md`](rom-image.md): the format,
`mkrom.py`, `fs_rom_image_header`/`fs_rom_image_files`). Model: Sonnet. Effort: M.

## Goal
`/sys` leaves the app image: the build writes `rom.bin` (16.6a's format) and flashes it into
a `rom` data partition; the kernel maps it at mount. The kernel link stops copying 5 MB
(`fs_rom_files.c`, measured 40.9 s link, TASK_NOTES 16.6) and a program-only change rewrites
only the `rom` region of the flash. With the `build_time.c` fix (step 4), a no-change build and
a program-only build no longer relink the kernel at all (today any build a minute after the
last one relinks: 44.7 s in `.ninja_log`, 2026-12-14).

## Decisions
- DECISIONS "Flash layout (16.6)" and filesystem.md "ROM disk in its own partition (16.6)".
- `kernel/partitions.csv`: `factory, app, factory, 0x10000, 0x400000` and
  `rom, data, 0x40, 0x410000, 0xBF0000`.
- API id: `rom.cmake` reads `ACE_API_VERSION` from `sdk/include/ace.h` (regex), passes it to
  `mkrom.py --api` and to the kernel as a compile definition on `fs_rom.c`
  (`FS_ROM_KERNEL_API`), so both come from the one header.
- Mapping: map the header's first 64 KB (`esp_partition_mmap(..., SPI_FLASH_MMAP_DATA)`),
  check it with `fs_rom_image_header`, unmap, then map `image_size` bytes (not the whole
  12 MB: the S3's MMU window is shared with the app and the 8 MB PSRAM). The mapping stays
  for the whole run. The `fs_rom_file_t` array (count x 12 bytes) is `malloc`ed once.
- Flashing: `esptool_py_flash_to_partition(flash rom "${rom_bin}")` adds `rom.bin` to
  `idf.py flash`, so `make flash` is unchanged. ESP-IDF 6's fast reflash (`--diff-with`
  against the `*_flashed.bin` copies it keeps in `build/`,
  `$IDF_PATH/components/esptool_py/run_serial_tool.cmake:98`) writes only changed sectors,
  so no make target of our own is needed.

## Steps
0. **Measure the link before changing anything** (5 minutes, numbers go in the commit
   message; does not block the rest). In `kernel/build/esp32s3`: `ninja -t commands
   ace-of-clubs.elf | tail -1` gives the link command; run it with `/usr/bin/time -v`
   (wall time, max RSS, major page faults = swapping), then again without `-Wl,--cref` and
   `-Wl,-Map=...`. The host is a Pi with 1.8 GB and ~700 MB in swap: this says whether the
   time goes to the 5 MB of `/sys`, the map file or memory pressure. Report the numbers to
   Andre; if the map file dominates, propose dropping `--cref` as a follow-up (not in this task).
1. **Smoke check first (stop and report to Andre if it fails).** Partition table change;
   `rom.cmake` builds `rom.bin` (step 2) and flashes it; `fs_rom.c` maps it (step 3) and logs
   the mapped address and size. `make flash` on the board (the partition table changes, so
   this first flash writes everything; nvs keeps its offset, the saved Wi-Fi survives).
   If `esp_partition_mmap` fails or the board misbehaves (PSRAM, cache errors), stop and report.
2. **Build** (`kernel/main/rom.cmake`): keep the program builds and every name check; instead of
   `rom_data`/`rom_table` and `fs_rom_files.c`, write a manifest
   (`${CMAKE_CURRENT_BINARY_DIR}/rom.manifest`, `name<TAB>path`, via `file(CONFIGURE)` so it
   changes only when the file list does) and an `add_custom_command` producing
   `${build}/rom.bin` with `mkrom.py`, DEPENDS on the manifest, every source file, the built
   programs and `mkrom.py`. `--max-size` is the partition's size
   (`partition_table_get_partition_info(size "--partition-name rom" "size")`); `--built`
   from `string(TIMESTAMP)` at configure time is fine (display only). An `add_custom_target(rom ALL ...)`
   makes `make` build it. Remove `fs_rom_files.c` and its OBJECT_DEPENDS. Update the file's
   top comment.
3. **Kernel** (`kernel/fs/fs_rom.c`): `fs_mount_rom()` finds the `rom` partition
   (`esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "rom")`), maps and checks as above,
   fills the static `files`/`file_count` the driver uses instead of `fs_rom_files`/
   `fs_rom_file_count` (remove those `extern`s from `fs_rom_dir.h`). On any refusal: log the
   reason and return an error; `main.c:67` prints the line on the terminal: make it print
   `ROM disk not mounted: <reason>` (add `const char *fs_rom_error(void)` to the private
   `fs_rom.h`, or a reason out-parameter: DEVELOP's choice, private header). Add hints to
   the API and blank reasons: `"...: run make flash"`. Without `/sys`, init fails and kshell
   starts (`main.c:96`), as today.
4. **Stop the per-minute relink** (`kernel/main/CMakeLists.txt:66-78`,
   `main/build_time.cmake`). Today the `build_time` custom target runs on every build and
   rewrites `build_time.c` whenever the minute changed, so every build relinks. Required
   behavior: a no-change `make` and a `make` after changing only a program do not relink
   `ace-of-clubs.elf`; any change to a kernel source (or a header it includes) still
   refreshes the time shown by kshell's banner (`kshell/kshell.c:495`). Suggested
   mechanism: make `build_time.c` an `add_custom_command` OUTPUT whose DEPENDS are the
   main component's other objects (`$<TARGET_OBJECTS:${COMPONENT_LIB}>` minus
   `build_time.c.obj`, if CMake/ninja accept it without a cycle), so the stamp is
   rewritten only when one of them was rebuilt. If that cannot be made to work cleanly,
   stop and ask Andre (the fallback is dropping the stamp and showing the
   `esp_app_get_description()` date, which goes stale: his call).
5. **Transparency:** the boot log line becomes
   `/sys: N files, B bytes, image of 2026-12-14 15:42, read-only`; `fs_rom_info()` fills
   the same time into the `/sys` mount row if `fs_mount_t` has a free-text field, otherwise
   log only (do not change `fs.h`'s struct for this).
6. **Measure** (in the commit message): no-change `make` time, `make` after touching one
   program's `.c` (both must show no kernel link), `make` after touching one kernel `.c`
   (relinks; kshell's banner shows the new time), the link step's time (`build/esp32s3/idf.log` or `ninja -d stats`), and the
   app `.bin` size. Compare with TASK_NOTES 16.6 (52 s, 40.9 s link, 6.3 MB bin).
7. **Docs** (same commit): `doc/internals/memory.md` flash layout table (`factory` 4 MB,
   `rom` ~12 MB); `doc/internals/filesystems.md` "The ROM disk" (lives in the `rom`
   partition, mapped at mount, the refusal reasons); `doc/internals/build.md` (`rom.cmake`
   writes `rom.bin`, `make flash` writes only what changed); `kernel/Makefile`'s header
   comment if it mentions the layout. `.claude/modules/kernel/filesystem.md`: the "Flash
   layout" bullet and the ROM disk build bullet (line ~36), Code map.
8. `.claude/COVERAGE.md` "Checks by hand": bump `ACE_API_VERSION` in a scratch build, flash
   only the app (`idf.py app-flash`), see "image built for API ..." and kshell; reflash.

## Tests
- `make test` (16.6a's tests still pass; `test_fs_rom`'s fixed table tests use their own
  array, unaffected by removing the globals).
- Board battery `make board-test`: the `/sys` checks (`sh.t`, `test_kshell.py`, every program
  run) prove the mapped disk; full run expected as the last baseline (618-621 passed).
- By hand once: `make erase` then `make flash` (a fresh board gets everything);
  touch a program, `make flash`, see esptool skip the app region.

## Open
Nothing. Step 0's numbers may suggest a follow-up task (map file, memory); Andre decides.
