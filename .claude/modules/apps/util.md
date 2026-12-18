# SDK util library (`sdk/util/`; task 16.26)

Helpers that several programs shared as copies, now one library compiled into each program that uses it (one source per header, like `sdk/wav/`). Behavior: `doc/developer/util.md`. Plans: none left (16.26c-e: `ui-doc.md`, `ui-dedup-core.md`, `ui-dedup-views.md`).

## Code map

- `sdk/util/net_util.h`, `net_util.c`: connect with timeout and cancel fd, TCP listen/accept, blocking flag, monotonic ms (16.26a; `ACE_UTIL_NET` in `sdk/ace.mk` and `sdk/ace-program.cmake`; `program_sources_<name>` in `kernel/main/rom.cmake` for ssh, gopher, telnet, nc, fetch, httpd, telnetd).
- `sdk/util/test/test_net_util.c`: host test on the loopback (`test/host.mk`).
- `sdk/util/path_util.[ch]` (`path_base`) and `file_util.[ch]` (`file_read_all`) (16.26b; `ACE_UTIL_PATH`, `ACE_UTIL_FILE`); tests `test/test_path_util.c`, `test_file_util.c`. Used by files, pixed, ide, help, mdview. The IDE's markdown-link and project-folder normalizers call `ace_path_resolve` (host tests build `kernel/lib/path.c` as `ace_path_resolve`).
- `sdk/util/fmt_util.[ch]` (17.2c1; `ACE_UTIL_FMT`; `fmt_size`, `fmt_date`, from Files); tested in `test_files`. Used by files and ftpwin.

## Decisions

See DECISIONS "Shared helpers (16.26)".
