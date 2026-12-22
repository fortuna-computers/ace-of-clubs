# Open questions

Provisional choices made in code or tests, waiting for a decision.

- **I2C details (task 10.1).** `ace_i2c_scan` lists the kernel's own devices too (0x68), reads and RAM writes allowed (18.20.2); a transfer is capped at 1024 bytes each way (EINVAL); a NACK and no device both give ENXIO; the timeout is twice the bits' time plus 50 ms; programs' buffers go straight to ESP-IDF (no copy into internal RAM). Lives in `kernel/proc/proc_ace_i2c.c`, `kernel/drivers/i2c/i2c.c`, `sdk/include/ace/i2c.h`; test `test/board/i2c.t`.
- **I2C scan votes (18.20.1).** 3 of up to 5 probes make a device. Provisional: change them if the measured scans say so. Lives in `kernel/proc/proc_ace_i2c.c`; measured 2026-12-21: 40 of 40 scans clean (before: a stray address in 4 of 20 with Wi-Fi on, none with it off).

- **CR LF from the terminal.** CR and LF each end a line, so a terminal that sends CR LF produces an extra empty line (same as Linux). Alternative: ignore LF right after CR. Lives in `kernel/drivers/tty/tty_ldisc.c` (`canonical_input`), test `test_cr_and_lf_both_end_a_line`.
- **GPT cards are not read.** A GPT card shows as one non-FAT slot (type EE). Lives in `kernel/fs/fs_mbr.c`, test `test_non_fat_slots_are_skipped`.
- **Clock prompts and CR LF.** The date/time prompts read lines in the TTY's canonical mode, so a terminal sending CR LF gives an extra empty line, which cancels the time prompt (see "CR LF from the terminal"). Lives in `kernel/clock/clock.c` (`read_answer`).
- **`format` prompt reads its own answer.** It accepts `y`/`yes` (any case); a terminal sending CR LF leaves the LF for kshell, which shows one extra prompt. Lives in `kshell_files.c` (`ask_yes`).
- **`format` on very small cards.** FAT32 needs about 65525 clusters; smaller cards (under ~32 MB) get "too small for FAT32" instead of falling back to FAT16. Lives in `kernel/fs/fs.c` (`fs_format_sd`).
- **`write` CR LF handling.** `write` and the `format` prompt read lines with `read_line()`, which skips an LF right after a CR so a CR LF terminal doesn't end `write` early. kshell's own line editor still treats both as Enter. Lives in `kernel/kshell/kshell_files.c` (`read_line`).
- **Kill timing.** A killed process stops at its next terminal read/write; after 2 s it is deleted by force, which can leave a lock taken (e.g. FatFs mid-write). Force-stop checked on the board with Ctrl-C on a Lua busy loop. Lives in `kernel/proc/proc.c` (`proc_kill`, `force_stop`).
- **`close(fd)` under a stream.** The stream keeps working on its own reference to the file until `fclose` (Unix would fail its next I/O with EBADF). Lives in `kernel/proc/proc_stream.c`.
- **`fdopen` mode not checked** against how the fd was opened; the file itself refuses a read or write it does not allow (EBADF). Lives in `proc_stream.c` (`proc_fdopen`).
- **`freopen(NULL, mode, f)`** (change mode only) fails with EINVAL and closes `f`: streams don't keep their path. Lives in `proc_stream.c` (`proc_freopen`).
- **`getcwd(NULL, size)`** fails with EINVAL (glibc would allocate a buffer). Lives in `kernel/proc/proc_files.c`.
- **Kernel tasks calling a program's file call** (`open`, `fopen`...) get ESRCH and an error log. Lives in `proc_files.c` (`lock_process`).
- **Opens of one path share one VFS fd** (`kernel/file/file_vfs.c`). Provisional: paths compared exactly (another spelling of a FAT name, `A` for `a`, gets FatFs's `EACCES` when the file is being written); a writer joining readers reopens the fd read-write, and if that fails the readers get `EIO`; neatvi arrow keys in insert mode end insert (`programs/vi/vi.c`, `vi_readiseq`).
- **`kill()` limits.** `kill(-1, sig)` ("every process") fails with EINVAL; init (pid 1) can't be ended (EPERM, as Unix protects it), though `kill(0, sig)` from init's own group would reach it; stop signals (`SIGSTOP`, `SIGTSTP`, `SIGTTIN`, `SIGTTOU`) fail with EINVAL (no job control); `SIGCHLD`, `SIGURG`, `SIGWINCH`, `SIGCONT` do nothing. Lives in `kernel/proc/proc_kill.c`, `proc_sig.c`.
- **Raw SD calls after a card swap.** `ace_sd_*` start the card when it isn't started, but after an eject it stays started, so a card swapped since keeps the old card's size and identity until the next `ace_fs_mount`. Lives in `kernel/proc/proc_ace.c` (`card_info`).
- **Ctrl-C during `system()`** stops the caller too: the command runs in the caller's process group, and without signals the caller can't ignore Ctrl-C as on Unix (Andre's choice until signals exist). Lives in `kernel/proc/proc_spawn.c` (`proc_system`).
- **Temporary files hold at most 1 MB** (`FILE_TMP_MAX`), in PSRAM; then writes give `EFBIG`. Lives in `kernel/file.h`, `file_mem.c`.
- **Pipe buffer: 4 KB in PSRAM**, writes up to 512 bytes atomic (POSIX's minimum `PIPE_BUF`). Lives in `kernel/file/file_pipe.c` (`PIPE_SIZE`) and `pipe_buf.h` (`PIPE_BUF_ATOMIC`).
- **Environment memory is the kernel's.** A process's variables are allocated from the kernel heap and freed with its slot, so `ps` doesn't count them in its memory. Lives in `kernel/proc/proc_env.c`, `proc_table.c`.
- **`posix_spawnp` with no PATH** searches `/sys`; an empty PATH entry is the current directory (POSIX). Lives in `kernel/proc/proc_spawn.c`.
- **`waitpid` by group** (pid 0 or < -1) fails with EINVAL; options other than `WNOHANG` too. Every end reports as an exit (`WIFEXITED`), with the 128 + signal code. Lives in `proc.c` (`proc_waitpid`), `proc_spawn.c`.
- **`tcsetpgrp(fd, 0)`** means "no foreground group" (not POSIX, which has no such value): it stands in for a shell ignoring SIGINT. `tcgetpgrp` returns 0 then. Lives in `proc_spawn.c`.
- **`access()` ignores the mode**: whatever exists is readable, writable and runnable (no permissions yet; writing to `/sys` still fails with EROFS). `stat()` on `/` and mount points reports a directory with nothing else filled in but the made-up `st_dev`/`st_ino`. Lives in `proc_files.c`.
- **sh: unquoted empty expansions are dropped** (`hello $UNSET` gets no argument) but values are never split into more words (`$X` with spaces stays one argument). Lives in `programs/sh/sh_expand.c`.
- **sh: background job table of 8.** A 9th `&` job still runs, but its end isn't announced and `jobs` doesn't list it. A job's exit code is its last command's. Lives in `programs/sh/sh.c`.
- **sh: `NAME=value` with anything else on the line** (`X=1 hello`, piped, redirected, `&`) is an error, not a one-command variable. Lives in `sh.c` (`assign`).
- **sh: foreground "Killed" message** only for exit 137; other non-zero exits print nothing (as other shells do; `$?` has the code). Lives in `sh.c` (`run_pipeline`).
- **Stack sizes of sbase tree walks** (`kernel/main/rom.cmake`): `ls` 80 KB, `rm` 40 KB, `du` 40 KB, `find` 64 KB, `cp`/`mv` 160 KB in PSRAM, sized for the deepest tree a 255-byte path allows (~126 levels; measured 530 B, 240 B, ~240 B, 160 B, 1.2 KB per level). Smaller stacks would crash the chip on deep trees (no memory protection). Provisional.
- **Leaving kshell doesn't restore graphics mode.** Entering kshell switches the graphics card to terminal mode; a program that was drawing finds it in terminal mode afterwards (the kernel doesn't know the card's state). Lives in `kshell_freeze.c` (`session`).
- **`sysconf(_SC_ARG_MAX)` is 16384** (`PROC_ARG_MAX`, `kernel/proc/proc_own.h`). Spawn copies arguments with no fixed limit; `xargs` and `find -exec {} +` batch command lines to this size. Bigger batches mean fewer processes but larger argument copies in PSRAM. Provisional.
- **`st_blocks` is the size in 512-byte units, rounded up** (`set_blocks`, `kernel/proc/proc_files.c`), not the clusters a file really takes (FatFs's stat doesn't say). `du` therefore shows data size, not space used on the card. Provisional.
- **`date` with an impossible date** (`date 990101012030`, month 99): sbase passes it to `mktime`, which rolls it over into a later valid date, and the clock is set to that, as on Linux. Kept upstream's behaviour. Provisional.
- **`ICRNL` honored, on by default (task 3.3.38).** neatvi clears only `ICANON|ECHO|ISIG` and expects Enter as `\n`, as on Linux where `ICRNL` is on by default. So the TTY got `TTY_CRNL` (in `TTY_DEFAULT_MODE`): in raw mode a typed `\r` is delivered as `\n` and echoed `\r\n`; termios reports and sets it as `c_iflag` `ICRNL` (0x100). sh's editor takes both. Alternative: patch neatvi instead and keep `c_iflag` ignored. Lives in `kernel/drivers/tty/tty_ldisc.c` (`tty_ldisc_set_crnl`), `kernel/proc/proc_termios.c`, test `test_raw_mode_crnl_turns_enter_into_newline`.
- **vi's stack size.** `program_stack_size_vi` is 32 KB (PSRAM); measured peak 6.6 KB editing a small file. Regex search and syntax highlighting on long lines not measured. Lives in `kernel/main/rom.cmake`.
- **`dlopen` of a name without a slash** (`dlopen("x.so")`) opens `x.so` in the current directory; POSIX would search a library path (`LD_LIBRARY_PATH`...). There is no library path yet; Lua always passes the paths it found on `package.cpath`. Lives in `kernel/proc/proc_dl.c` (`proc_dlopen`), `sdk/include/dlfcn.h`.
- **`dlerror` message lifetime.** The message lives in the process's record and is overwritten by the next failing `dl*` call (POSIX only promises it until the next `dlerror`). Lives in `kernel/proc/proc_dl.c`.
- **ABI v1 freeze.** The ABI is documented (`.claude/modules/kernel/syscalls.md`) but v1 is a draft: symbols may still be removed or change meaning (recorded in DECISIONS). Provisional: stays a draft until Andre names the point (candidates: before 9.0's GUI calls, or before the first program built outside this repo). Lives in `sdk/include/ace.h` (`ACE_API_VERSION`), `sdk/symbols.txt`.
- **Lua `posix` details.** Provisional: an integer is accepted wherever a `posix.fd` is (0-2 never closed by the GC); `read` returns `""` at end of file (nil only for errors) and at most 4096 bytes a call; `tcgetattr` gives named fields (booleans and `v*` integers), `tcsetattr` changes only the fields given; `kill` defaults to SIGTERM; `utime` sets access and modification time to the same value (newlib lacks `UTIME_OMIT` here); `ace.tty_is_shown` takes integers only. Lives in `programs/lualib/posix.so/posix.c`, `programs/lualib/ace.so/ace.c`.
- **sh names a fault by exit code alone.** `waitpid` reports a killed process as a normal exit with 128 + signal (no `WIFSIGNALED`), so `sh` prints `Segmentation fault` for any 139, also from a program that returns 139 itself (bash would not). Provisional: accepted; a real fix is `WIFSIGNALED`-style statuses (an ABI change). Lives in `programs/sh/sh.c` (`end_messages`), test `test/board/crash.t`.
- **Message queues** (task 6.3; `.claude/modules/kernel/ipc.md`). Provisional: names up to 31 characters, `"/"` and no other `/`, not `.`/`..`; `read`/`write` on a queue fd receive/send at priority 0 (so a queue put on a child's stdin/stdout works); `mq_notify` is ENOSYS (no signal handlers); `mode` is ignored (no users); `mq_setattr` changes only `O_NONBLOCK`; a blocked call the wait check stops fails with EINTR; table full is ENOSPC (Linux's choice). `/mq` is listed in `/` but not in `fs_mounts`/`ace_fs_mounts` (not a volume). The `mq` command has no `create`, and `send` refuses a queue no one holds. Lives in `kernel/ipc/`, `kernel/file/file_mq.c`, `kernel/proc/proc_mq.c`, `programs/mq/`.
- **poll and select** (task 6.4; `files.md` "Waiting on several files"). Provisional: kinds that never wait (VFS, memory, directory files) are always `POLLIN | POLLOUT`; `POLLPRI`/`POLLRDBAND`/`POLLWRBAND` are never reported; a pipe's write end is `POLLOUT` only with 512 bytes free; `poll` takes at most 64 entries (EINVAL); `select` leaves `timeout` unchanged (Linux lowers it); every change nudges every poller; with all 64 poller slots taken a poll steps every 10 ms; the bit values are ESP-IDF's (`sdk/include/sys/poll.h`), not Linux's. Lua `posix.poll`'s timeout is in seconds like `posix.sleep` (luaposix's is ms). `mq recv` with several names prefixes each message with `NAME: ` and counts `-c` over all queues. Lives in `kernel/file/file_poll.c`, `kernel/proc/proc_poll.c`, `programs/lualib/posix.so/`, `programs/mq/`.
- **An fd used by one thread while another closes it.** fds are looked up without taking a holder (`proc_file_at`: only one task used them before threads), so `close(fd)` in one thread while another reads it frees the file under the reader (a kernel use-after-free). A program bug in POSIX too; taking a holder per call would leak the file when a reader is stopped mid-read. Lives in `kernel/proc/proc_files.c`.
- **Exit with busy threads takes 2 s.** `exit()` or a kill waits up to 2 s for the other threads to reach a check, then deletes them (a lock one held stays taken). A thread that only computes always costs the full 2 s. Possible later: delete at once a thread whose saved PC is in the program's code (no kernel lock can be held, the crash-isolation rule). Lives in `kernel/proc/proc.c` (`stop_other_threads`).
- **Per-process state that POSIX makes per-thread:** `dlerror()`'s message and the fault record (two threads faulting at once: one report). Lives in `proc_dl.c`, `proc_fault.c`.
- **`clock()` forgets ended threads:** it sums the running threads' FreeRTOS counters. Lives in `kernel/proc/proc.c` (`proc_cpu_time_us`).
- **`thread_local` is caught at load, not at build:** TLS needs no symbol, so the SDK's symbol check misses it; the loader refuses `R_XTENSA_TLSDESC_*` (`info=51 is not supported`). A `readelf -r` check in `sdk/check_program.cmake` would catch it at build time.
- **kshell and a wedged lock holder (13.1).** If a frozen task holds a lock kshell needs and is itself stuck (waiting for something that never comes), priority inheritance can't help and the kshell command hangs; provisional: no timeout, a reset is the way out. Lives in `kernel/kshell/kshell_freeze.c`.
- **kshell `date` takes arguments (13.1).** `clock_ask()` reads a TTY, which the rewritten kshell no longer has, so `date YYYY-MM-DD HH:MM[:SS]` sets the clock through `clock_set()` instead of prompting. Alternative: give `clock_ask` an I/O callback (changes `clock.h`). Lives in `kernel/kshell/kshell.c` (`cmd_date`), parsing in `kshell_parse.c` (`kshell_parse_datetime`).
- **kshell `edit` keeps bytes as they are (13.1).** No line-end conversion: a CR (DOS line ends) shows as `?` and is kept; a file with no final newline is saved without one; invalid UTF-8 is kept (shown as the terminal shows it, or `?` for a run of stray continuation bytes). Ctrl-S/Ctrl-Q are the save/quit keys although some terminals use them for XON/XOFF flow control (the CH340 link and the graphics card don't). Lives in `kernel/kshell/kshell_edit.c`, `kshell_edbuf.c`.
- **Config** (task 7.1; `.claude/modules/kernel/config.md`). Provisional: comments only at the start of a line (values may hold `#` and `;`); no quoting, so a value can't start or end with a space (set refuses it, EINVAL); bad lines skipped and logged on every read; a key given twice, the last counts; a set replaces the first line and drops later duplicates; files limited to 16 KB; the SD file is replaced by write-beside, unlink, rename, so a power cut between the last two leaves only `/sd/etc/system.conf.new` (not picked up); `config` prints every value, secrets included; `ace_config_get` on a too-small buffer gives ERANGE and "". Lives in `kernel/config/`, tests `kernel/config/test/test_config_parse.c`, `test/board/config.t`.
- **Upstream sbase `xargs` defaults to `/bin/echo`** when given no command; left unpatched after the ROM disk moved to `/sys` (`programs/sbase/xargs.c`). Provisional: `xargs` with no command fails to find `/bin/echo`.
- **Sockets (8.8; `networking.md`).** `close(1); dup(s)` doesn't move stdout's stream (only `dup2` does); fine until a program needs it. Lives in `kernel/proc/proc_files.c` (`proc_streams_follow`).
- **UART garbling and the shared GPIO44 (hardware; STATUS "UART input garbling").** Measured 2026-12-07: typed bytes reach the board with bits flipped (mostly 0 to 1), 0 of 100 lines garbled with Wi-Fi off, 20-63 of 100 with it on (unchanged by Wi-Fi TX power, the UART clock source or the RX glitch filter); long gap-free bursts slip after ~130-250 bytes even with Wi-Fi off. Likely cause: GPIO44 has two push-pull drivers (the CH343 bridge and the graphics card's TX), pushed over by supply noise from the radio and CPU load; not proven. The I2C phantoms at 0x32/0x34 (0x68 >> 1) and a scan that missed the clock once look like the same noise. Andre chose the card on its own UART RX pin (DECISIONS "Graphics card serial on its own pin (16.8)"); first confirm by unplugging the card's TX. Since 2026-12-20 the first step is the no-hardware 16.8d (DECISIONS "Card releases its TX when idle (16.8d)"). Provisional: the runner echo-checks and retypes sh lines (`test/board/run.py`); `test_kshell.py` runs with Wi-Fi off; `i2c.t` checks only the clock's line; the long-burst test skips on garbled bytes.
- **kshell over the UART is unusable with Wi-Fi on** (nearly every line garbled, 12 of 30 even with the hogs yielding). Hardware fix, or should kshell's freeze change? Hidden by the kshell test running with the radio off. Lives in `test/board/test_kshell.py`, `kernel/kshell/kshell_freeze.c`.
- **`wifi.t` race (seen once in 4 runs).** After `wifi off`, `wifi` showed "state connected" with 0.0.0.0 addresses, then scan/connect failed with "Network interface is not configured". A kernel `net_wifi` state bug, not the UART; not investigated. Lives in `kernel/net/net_wifi.c`.
- **`wifitest` scan EIO while connected (8.1/8.8).** The scan fails with EIO against a real network (`programs/tests/wifitest/wifitest.c:120`); first battery run with a real connection. Provisional: not investigated.
- **NTP (8.3; `clock.md`).** Provisional: a backward step is applied unchecked; no daylight saving (`clock.utc_offset` is edited by hand); the boot date prompt still appears when the chip was never set, before Wi-Fi is up; with the bench online `ntp.t` sets the clock to -03:00 time; not tried against a real NTP server. Lives in `kernel/net/net_ntp.c`, `test/board/ntp.t`.
- **TLS details (8.11; `networking.md` "TLS").** Provisional: a handshake runs on the calling thread's stack (~5 KB), so a program with the default 8 KB stack and deep frames could overflow (`fetch` and `tlstest` have 16 KB); `FIONREAD` on a TLS fd counts the socket's raw bytes, not decrypted ones; an already-TLS fd with all 12 sessions taken gives ENFILE, EALREADY only when a slot is free. Lives in `kernel/net/net_tls.c`, `kernel/file/file_sock.c`, `kernel/proc/proc_tls.c`.
- **Lua `ssl` (8.17).** A scheme-changing redirect (http to https) loses the request's `cafile`/`verify` (`socket.http` builds a new `create` from the new table). Lives in `programs/luassl/`.
- **telnet (8.9).** Provisional: Ctrl-] in line mode works only followed by Enter (no VEOL in our TTY; Ctrl-C is the immediate escape); Ctrl-D in line mode is ignored (revisit if a real service needs it); a telnet killed from kshell while raw may leave the terminal raw (check `proc_termios.c`; `ping` has the same question). Raw mode against a real server (telehack.com, towel.blinkenlights.nl; NAWS after a font change; Ctrl-] in both modes) not tried. Lives in `programs/telnet/`.
- **telnetd (8.6a).** Provisional: `kshell` typed in a telnet session is not blocked: it freezes the board and opens on the UART/screen, not over telnet (documented). Lives in `programs/sh/telnetd/` (sh's `kshell` built-in is untouched).
- **fetch (8.5).** No timeout option (`-m`); add it if stalls bite. Lives in `programs/fetch/`.
- **gopher (8.10).** Open: bookmarks, Gopher+, `gophers://` (TLS), Latin-1 text, offering `fetch` for `h` items, images through the graphics card; a kill leaves the terminal raw on the alternate screen (no `atexit` in the SDK); the screen is redrawn whole on each key and may flicker on the real UART. Not tried by hand with Wi-Fi: floodgap menus, long text, Veronica search, binary download, a [TEL] item, resize, cancelling a slow fetch, non-ASCII text. Lives in `programs/gopher/`.
- **Window manager (9.1.1-9.1.3; `programs/wm/`).** Provisional: menus one level of submenus deep; limits 12 titles, 255 items, labels 40 bytes, titles 20, one 8 KB message; a drop-down taller than the screen is cut (no scrolling) and may end on a separator; shadow corners show the desktop color, not its pattern; bar titles that don't fit are left out; the theme isn't shared with clients (9.2's toolkit); any client may send `THEME_RELOAD`; the check mark exists only in font 0. Start menu: command lines are split on spaces with no quoting and the first word must be an absolute path; "clock not set" means before 2026-01-01; Wi-Fi polled every 2 s; one WM dialog at a time (a second request is ignored); About has no free memory (no call gives it). `ace_halt` idles with everything powered (no deep sleep) and the BOOT button still enters kshell. Windows: minimize = off screen; the Windows menu is in stacking order, the switcher in MRU order and shows 12 rows (scrolls); no keyboard shortcuts for minimize, maximize or close. Also the card stopping its window events after a move to x = screen width (DECISIONS "WM menus, Start menu and window states as built").
- **Development speed (16.1).** Provisional: /dev agents run the board tests 2-3 times at most; check the next task transcripts to see whether the cap is right. Plans over about 200 lines break the plan size rule: `plans/ui-core.md` (402 lines), which a PLAN session can split. Code maps like the WM's (`modules/apps/gui.md`) for kernel proc, fs and net if their tasks show the same context growth.
- **Text area (9.2.11; `sdk/ui/ui_area.c`, `ui_rows.c`).** Provisional: no flag to swap Tab and Ctrl+Tab for forms; whole-widget repaint per key and whole-text relayout per change (fine at 16 KB; measure on the board if a log with a high limit feels slow); a selection over a line's end shows nothing for the `\n` (Notepad style); many spaces at a row's end leave the cursor past the visible edge; no undo (9.8), double-click select (9.2.15).
- **Clipboard: built-in menu vs a program's popup (9.2.13).** If a program opens its own popup on a field and, before its answer, the user opens the built-in one, the first one's close clears `own_menu` and the built-in pick goes to `UI_MENU`. Rare, not handled. Not built: other clipboard types, primary selection, change notifications, Paste greyed when empty, undo.
- **Dialog look, to check by hand (9.2.12).** Layout numbers, the 2/3 limit, icon look, English labels and the modal behaviors (uidemo "Dialogs": clicking the blocked owner raises the dialog, its close box does nothing, Alt+Tab shows one entry, minimize/restore, drag the owner) not yet checked by Andre. With a chain of two or more dialogs, clicking the owner raises the top dialog but not the middle ones. `uitest` cannot reach the box inside the `_run` forms (the copy into `buf` is host-tested only).
- **Label test coverage (16.2).** Other transparent widgets with text: none in `sdk/ui` (check box, radio, group caption draw their own face); board `ui.t` doesn't check a label's text change, only the host test.
- **Clipboard: context menu precedence (9.2.13).** A program's own `UI_CONTEXT` callback on a text field or area replaces the built-in Cut/Copy/Paste menu (no merging). Lives in `sdk/ui/ui_field.c`, `ui_area.c` (`UI_MSG_CONTEXT`); host test in `test_ui_field.c`.
- **Dialogs (9.2.12; plans `ui-dialog.md`, `ui-msgbox.md`).** Provisional: an owner minimized when a dialog is created is restored by the WM; on a blocked owner the close box is ignored, minimize and maximize work; no visual cue (flash, beep) for a click on a blocked owner; owned non-modal windows (tool palettes) are refused (reserved); no application-modal flag. Message/input box: layout numbers (12 px margins, 8 px gaps, 32 px icon, 2/3-screen width limit), icon colors from the fixed palette (no theme roles), English button labels; no validation hook, multi-line input or custom button labels (use `ui_dialog_new`).

- **Group box, image, progress bar look (9.2.10).** A disabled image looks like an enabled one (the card has no gray-out). Provisional: busy animation 50 ms and 4 px steps, block size max(8, inner/4), group box caption at x 8 with the frame from half the font height; Andre checks on screen. No vertical progress bar. In `sdk/ui/ui_group.c`, `ui_image.c`, `ui_progress.c`.
- **Double-click (9.2.15a; `sdk/ui/ui_field.c`, `ui_area.c`, `ui_list.c`, `ui_edit.c`).** Provisional: no triple-click line select (the card reports a triple as double then single); Shift+double-click acts as a plain double-click.
- **Lua ui binding (9.2.14; plans `ui-lua.md`, `ui-lua-custom.md`).** Provisional (Claude's picks while planning): windows take a table like other constructors (`ui.window{title=...}`); integer dialog results 1-4 refused (they'd read back as `'ok'`...); `enabled`/`visible` read the effective value and write the widget's own; library-made widgets (a box's buttons) wrap as kind `'widget'`; a menu item without `id` uses its label; the input box keeps the 255-byte limit; `onpaint` always counts as handled; a handler error inside a proc acts as unhandled; key names lowercase in key events, case-insensitive in menu key strings; `free()` of a shown image raises; images keep their bytes in PSRAM for the re-upload. Built in 9.2.14a (`programs/lualib/ui.so/`): `focusable` reads nil until set (the kind's default is not readable); `ui.font_dialog` waits for 9.2.20.

- **Pseudo-terminals (15.3).** (a) `TIOCSWINSZ` on the UART terminal is `ENOTTY` for now (`proc_termios.c`). (b) No session or controlling terminal: a child can `tcsetpgrp` any terminal fd. (c) The echo is cut (and logged) when a pty's 4 KB output buffer is full; rare (`tty_pty.c`). (d) The mirror logs every pty byte on the debug console (a 20 KB flood makes ~300 lines); `CONFIG_TTY_MIRROR`. (e) Lua `posix.openpty` is not done (DECISIONS "Pseudo-terminals (15.3)", decision 8).
- **libvterm (15.1).** Peak memory while parsing is not measured (only the screen: ~75 bytes a cell); `test-sdk` does not build a program with `ACE_VTERM` under both recipes (globs and flags mirrored by hand, `sdk/ace.mk`, `sdk/ace-program.cmake`). Programs using it need `-w` (upstream warns under `-Wextra`).
- **Wi-Fi config app details (9.4a).** Hidden networks (empty SSID) are not listed and there's no "Other..." button (the `wifi` CLI joins them); a scan that hits EBUSY (connecting) is not retried by itself; no menus, fixed window size, status polled every 1 s; Configure... raises only the copy the WM launched (one started from a shell isn't found: Configure... starts another copy). Not checked on the card by hand: the drop-down, Configure... twice, real connects, Forget, the check box. Lives in `programs/wificonf/`, `programs/wm/wm_start.c`.
- **GUI terminal (9.3a/b; `sdk/ui/term/`, `programs/term/term.c`).** (a) A public way to get a font's cell size before a widget exists (`ui_font_size(slot)`?); `term` has a local table now. (b) Writes to the pty master block when its buffer is full: fine for typing, a large paste freezes the window until the command reads. (c) libvterm's `sb_pushline` gives no continuation flag, so a scrollback row that filled the whole width counts as wrapped (an exactly full hard line joins with the next one when copied). (d) Mouse move without a button (xterm mode 1003) is not reported: the library sends moves only with a button held. (e) No `ESC[18t` size report as the card does; no key repeat in the widget (the card's terminal mode repeats). (f) Scroll speed unmeasured on the board (damage redraws whole rows). (g) Not tried by hand on the card: typing, colors, `vi`, resize, closing with a job running, mouse selection, wheel.
- **Boot into the GUI (9.6; `programs/init/init.c`, `test/board/run.py`).** (a) A crash or abort of `run.py` leaves `init.session = sh` on the card (the next boot shows the terminal, not the GUI): `config unset init.session` puts it back. (b) With the wm running, sh's output on the UART isn't on the card's screen (the GUI covers it); not checked by hand. (c) The BOOT button entering kshell while the wm runs: not checked.
- **PgUp/PgDn failure in `term` not reproduced.** Andre reported it; reading the widget path (card event -> ui key -> libvterm -> `UI_TERM_INPUT`) shows plain PgUp/PgDn reach the program as `ESC[5~`/`ESC[6~` (host test added in `sdk/ui/test/test_ui_term.c`). The cause was likely `vi` ignoring them (fixed). Open: confirm in `term` with Andre which program misbehaved.
- **SSH client open points (8.12, built 2026-12-14).** Stack peak of `ssh` not measured (16 KB is a starting value, `rom.cmake`); `ssh_hostkey_ok` failure prints no message; real password login, vi/top over ssh, resize and flow control not run (by hand); Monocypher 4.0.2 vs 4.0.3: Andre's call; test vectors made with cryptography 43.0.0 (plan said 48.0.1).
- **SSH client limits (8.12).** Provisional: a server rekey (OpenSSH does it after ~1 GB with chacha20) ends the session ("not supported"); hashed known_hosts entries (`|1|...`, Debian's default) are skipped, not matched (needs HMAC-SHA1); no post-quantum kex (`mlkem768x25519-sha256`, OpenSSH 10's default; curve25519-sha256 is still accepted); no `-i -o -t -v`, forwarding or agent. Lives in plans `ssh-proto.md`, [`ssh-client.md`](plans/ssh-client.md) (later `programs/ssh/ssh_proto.c`, `known_hosts.c`).
- **Tree view (9.2.17, planned; plans `tree-view.md`, `tree-lines.md`).** Provisional (Claude's picks while planning): `ui_tree_expand(open)` from the program emits `UI_EXPAND` (a fill request; an exception to "program calls are silent"), closing from the program is silent; opening a branch near the bottom doesn't scroll to show its kids; `ui_tree_select` of a hidden node selects it without opening its ancestors; indent 16 px, 9x9 boxes; the lines' color (EDGE, as built in 9.2.17c, vs a mid gray) for Andre to check in uidemo (Tree window). Left out: type-ahead, multi-selection, drag-and-drop, in-place rename (9.9 may want the last two), a Lua binding.
- **Markdown view (9.2.18, planned; plans `md-doc.md`, `md-layout.md`, `md-view.md`).** Provisional (Claude's picks while planning): entering the widget with Shift+Tab focuses no link (no direction known on focus-in); on resize the first visible block stays at the top; a table that doesn't fit even at 4 cells a column is cut at the right edge; bullets fall back to `*`/`-`/`+` (or `○`/`■`) where a font lacks `•`/`◦`/`▪`; spacing metrics (block gap `ch/2`, indents `2*cw`) in `view_layout.c`. For Andre to check by eye in `uidemo`: the half-slant italic and the overstrike bold. Left out: hover, images (alt text only), horizontal scroll, a Lua binding; selection and copy is task 9.2.18d. 9.2.18d provisional: no "Copy link address" in the context menu; no triple-click (the library has none); positions in a generated text (bullet, number, bracket) snap to the text beside it.
- **Code editor (9.2.19, done a-d; 9.5d options).** Provisional (Claude's picks while planning): U+FFFD per bad byte; positions past a line's end clamped (no virtual columns); vertical scrollbar always shown; bracket search up to 10,000 lines; default syntax colors and bold keywords (Andre checks in uidemo); no nested highlighting in Markdown fenced blocks; C initializers at depth 0 fold like functions; vi: vim's behaviors where vi and vim differ (`cw` = `ce`, `w` stops at empty lines, `.` of a visual op by size, quotes text objects on one line, `t;` skips), a steady block cursor, `UI_CODE_VI_STATUS` also on `ui_code_set_vi` (an exception to "program calls are silent"), no `\c`/ignorecase, `:s` only on the current line and `%`; two copies of neatvi's regex (`programs/vi`, `sdk/regex`). Also provisional (c1-c4, d): counts on `i a o R` are ignored (vim repeats the text); after redo the cursor is at the end of the change (vim: the start; needs a `code_buf` change); non-ASCII characters are all word characters; vi edits ignore `ui_code_set_readonly`; yanks over 64 KB stay in the vi register and skip the WM clipboard (logged); neatvi's regex never matches an empty line (not even `^$`) and has no `\w`, `\>` at a retry offset is not fixed; the fold regions and the widest line are rescanned over the whole text after each edit (O(lines): measure on the board with a big file). `sdk/ui/code/`.
- **Window screenshot colors (12.3b).** `screenshot -w` shows the window's title bar in its unfocused colors (white) while the full-screen shot taken right after shows it focused (blue); seen twice with uidemo's Dialogs window. The WM only sends the rectangle, so it looks like the card's capture (12.3a). Andre to compare with the monitor; if it is the card, a card bug report. Lives in `programs/wm/wm_shot.c`, `kernel/tools/screenshot.py`.
- **Documentation 12.2 (provisional).** Examples were only compiled/parsed, never run on the board; the I2C example reads a device given on the command line (the RTC at 0x68 is mostly read-only for programs); `doc/internals/networking.md` TLS/NTP text comes from module notes, not rechecked against `net.c`; the hardware pinout comes from the driver sources, not the KiCad file; driver/module pages keep the headers' wording with no per-function examples. Where: `doc/`.
- **WM client limit (seen in 12.2 screenshots).** With ~5 GUI clients connected the WM refuses the next one ("HELLO from N: its queues are gone": the client's mq_open fails, likely its 16-fd table). May matter once several apps run at once. Provisional: nothing done. Lives in `programs/wm/wm_clients.c`, the client library's mq_open.
- **`kill` through kshell-drive.sh.** `kill PID` typed right after `kshell@3` sometimes did not take (three uidemos left running). Provisional: not looked into.
- **`test_kshell.py` setup flake.** "gpio isr service already installed"; not looked at (seen in 16.3).
- **Missing screenshots.** The Start menu and Wi-Fi drop-down have none (menus need a click or F10 on the card).

## Notepad (9.4d)

- Notepad's 64 KB file cap (`NP_MAX`) is provisional: 9.4d1 measured `ui_area_replace` on a 64 KB area on the board (`uitest areabench`, 2026-12-14): 78 ms per edit with wrap on, 61 ms off; both above ~50 ms, so Andre decides whether it drops to 32 KB (the paint of the whole text, not the edit, is likely the cost). The 32 KB undo history cap per widget (`UI_UNDO_MAX`) is provisional too.
- **Terminal cursor after reset** (9.3c2): a full reset (RIS) or DECSCUSR 0 may give libvterm's blinking block instead of the configured `[term]` cursor. Provisional: accepted if restoring is not cheap. Lives in `sdk/ui/term/ui_term.c` (`on_settermprop`).
- **Window resize past the screen** (9.3c3): `ui_window_resize` with a size larger than the screen: provisional, the WM places or clips as it likes and the program follows its GEOMETRY. Lives in `sdk/ui/ui_window.c`, `programs/wm/wm_windows.c` (`win_configure`).

## Pixel editor (9.10)

- **Grid repaint speed.** The zoomed grid is drawn as rectangles (same-color runs merged, visible part only); a 640x480 noisy image at low zoom may need tens of thousands of rects per repaint. Provisional: accepted. 9.10b did NOT measure it (built unattended, nobody to watch the card): Andre to time a 640x480 noisy image at 1x and 2x by hand. Fallback if slow: build the visible part zoomed as an FVB, upload it to a slot and draw it with one image command. Lives in `programs/pixed/px_canvas.c`.
- **Preview of images bigger than the panel** shows their centered part (the `ui_image` widget centers). Lives in `programs/pixed/pixed.c`.

- **Fill and Clear** record an undo step even when no pixel changes; a pointer leaving the canvas mid-stroke goes on (the mouse is captured). Menu commands are ignored while a stroke is in progress. Lives in `px_canvas.c`, `pixed.c` (9.10b).

## File manager (9.9)

- **No "Yes to all"** on name clashes (the message box has Yes/No/Cancel only): each clash asks. Lives in `programs/files/files_job.c` (9.9d).
- **Binary files open in `/sys/hexedit`**, which doesn't exist yet (task 9.16): the spawn fails with an error box. Lives in `programs/files/files_open.c`.
- **Read-only places by path prefix** (`/`, `/sys`), not by asking the file system. Lives in `files_path.c` `fp_read_only`.
- **Not planned:** list columns, properties, cross-window drag (needs a WM protocol message), a Lua binding of drag-and-drop.

## WM virtual desktops (9.14)
- **`wm list` shows no desktop.** A desktop column would change the LIST reply (protocol), against the "no protocol change" choice; add it with the first protocol change that needs desktops. Plan `wm-desks.md`.
- **Client popups hide with their desktop** (and get `POPUP_OUTSIDE` on a switch); one a program keeps open comes back with its desktop. `wm_windows.c` (9.14a).
- **The WM's own dialog (About, Restart, Turn off) shows on every desktop**: it is outside the window table. `wm_dialog.c`.

## IDE (9.5)
- **The last line of run output without a newline is not scanned** for `file.lua:N:` (`ide_errscan.c`, 9.5e1).
- **`ui_split`**: no mouse cursor change over the bar, no keyboard way to move it, no collapse by double click (9.5b).
- **File dialog folder mode** (9.5c): the uitest check only opens and cancels (no public child accessor to read the rows; the host test checks them).
- **Files changed outside the IDE aren't noticed** (no reload prompt; saving overwrites them). `programs/ide/ide_tabs.c` (9.5e2).
- **No keyboard focus on the tab strip** and no drag reordering (`ui_tabs`, 9.5a).

## tar stops at a symlink entry (3.15b)

- sbase's `tar -x` stops the whole extraction at the first entry the SD card can't hold (symlink, hard link, device, FIFO: `symlink`/`link`/`mknod` fail with EPERM; `eprintf` at `programs/sbase/tar.c:310-337`). Provisional: kept as upstream (the message names the entry). Alternative: an `ACE PATCH` that warns and skips such entries, so archives from a PC with a stray symlink still extract. Lives in `programs/sbase/tar.c`.
- **Audio wiring unknowns (11.1, closed without bench checks).** (1) The NS4168's CTRL pin selects shutdown / one channel / the other by voltage band, and the amp board's L/R pad may put a divider on it; GPIO 2 at 3.3 V overrides it, so the speaker plays only one channel (which one is unchecked). Provisional: 11.2a sends the same samples on both channels and reports whether the speaker and the headphones both sound. **11.2a heard (2026-12-14, Andre):** `tone` (32-bit slots, both): headphones both ears, speaker silent. `tone both 16`: speaker only, headphones silent (or not noted). `tone left` (32): nothing. `tone right` (32): headphones both ears, speaker silent. So the DAC/headphones and the speaker amp lock to different slot widths, and in 32-bit mode only the right slot reaches the DAC. Second round: `tone left 16`: nothing; `tone right 16` and `tone both 16`: speaker plays. So both outputs play only the right slot; headphones need 32-bit slots, speaker 16-bit slots; no single width served both until the third round: `tone right` with 24-bit slots (48 fs, MCLK multiple 384) plays on both (headphones high, speaker a bit faint); 32 msb: both (medium / very faint); 16 msb: both (medium / very loud); 24 msb: both (very loud / medium). Level differences look like bit-alignment effects. Fourth round: `tone left 24`: nothing; `tone both 24`: speaker faint, headphones loud. So the left slot is silent on both outputs at every setting tried: treat the hardware as right-slot-only (headphones play it in both ears). **Fifth round (16.39a, 2026-12-15, `audio sweep`, 1 kHz, -48..0 dBFS, mixer bypassed; headphones / speaker, first level that distorts):** `32 16 philips`: clean to 0 / no sound; `32 32 philips`: no sound / clean; `16 16 philips`: no sound / clean; `24 16 philips` (the driver's setting): distorted at every level / distorts from -24; `24 24 philips`: no sound / clean; `32 16 msb`: -6 / no sound; `32 32 msb`: no sound / -6; `16 16 msb`: no sound / -6. So the fault was the format: the headphones are clean at 32-bit slots with 16-bit data (Philips), the speaker at none of those but at 16/16, 24/24 and 32/32 Philips; the two outputs want different formats, and no row serves both. Left/right-only rows not run. (2) The card drives GP11 (BEEP) low after `output_start` and high for 100 ms per bell, but only with its setup menu's Bell = audible (default visual); the card's own 2N7000 buzzer on GP11, if fitted, sounds too, so 11.3a may beep twice. Provisional: 11.3a checks the BEEP line with Bell = audible and reports a double beep.

## System monitor sizes and rates (9.18)

- Provisional picks, agreed in a defaults sheet but not tried on the screen: panel 128 px wide, top right, 8 px margins; charts 120 × 24 px with 120 s of history (1 px/s); public IP every 10 min (1 min after a failure); default `monitor` color. Lives in `programs/wm/wm_monitor_data.c` and `wm_pubip.c` once built (plans `sysmon-panel.md`, `sysmon-pubip.md`). Revisit after Andre sees it.

## I2C GUI scan on the UI thread (10.2)

- **I2C GUI scan on the UI thread.** `ace_i2c_scan` probes 112 addresses (3 to 5 probes each since 18.20.1, 50 ms timeout and one retry each, `kernel/drivers/i2c/` `PROBE_TIMEOUT_MS`); normally well under a second, but a stuck bus could freeze the window for about 34 s (worst case, not measured). Provisional: called directly from the Scan callback (simplest). Alternative: a thread + pipe + `ui_watch_fd`, as `wificonf`'s scan. Lives in `programs/wm/i2cgui/i2cgui.c`.

## Audio mixer numbers (11.2c)

- **Audio mixer numbers.** Provisional, agreed in a defaults sheet but not heard yet: task `audio_mix` at priority 10 on core 1; volume curve gain = (v/100)²; default volume 50; limiter release ~200 ms (1/35 of full gain per 5.8 ms block). Live in `kernel/audio/mixer.c` and `mix.c` once built (plan [`audio-mixer.md`](plans/audio-mixer.md)). Revisit when the beep and synth are heard.
- **Beep numbers (11.3a).** Provisional, from a defaults sheet, not heard yet: 880 Hz sine, 100 ms, 5 ms linear fades, amplitude ±8000 before the master volume; a restart mid-beep jumps to the fade-in. Live in `kernel/audio/beep_gen.c` once built (plan [`audio-beep.md`](plans/audio-beep.md)). Revisit when heard.
- **Volume save delay (11.3d).** The volume is written to `/sd/var/volume` 1 s after the last change, so a reboot or power-off within that second loses it; no shutdown hook flushes it. Lives in `kernel/audio/volume.c` once built (plan [`audio-volume.md`](plans/audio-volume.md)).

## Synth numbers (11.3b)

- **Synth numbers.** Provisional, from a defaults sheet, not heard yet: level 100 = ±8000 before the master volume; default envelope (NULL) 5 ms attack, 0 decay, sustain 100, 50 ms release; a stolen note fades over 44 samples (~1 ms); sine from a 256-entry table without interpolation; noise from a 16-bit LFSR (taps 0xB400). Live in `kernel/audio/synth_core.c` once built (plan [`audio-synth.md`](plans/audio-synth.md)). Revisit when heard (11.9).

## PCM level (11.3c)

- **PCM level.** Provisional, from a defaults sheet: PCM samples enter the mixer at full scale before the master volume, so a loud WAV is far louder than the beep (±8000) and the limiter pumps when both play; no per-stream gain ("Master volume only"). Lives in `kernel/audio/pcm.c` once built (plan [`audio-pcm.md`](plans/audio-pcm.md)). Revisit when heard (11.10).

## Synth program patch (11.9b)

- **Synth program patch.** Provisional, from a defaults sheet: `synth` does not save its patch between runs; it starts at Square, level 50, attack 4 ms, decay 100 ms, sustain 50 %, release 289 ms. Lives in `programs/wm/synth/synth.c` once built (plan [`synth-app.md`](plans/synth-app.md)). Revisit after playing it.

## MOD truncated samples (11.12a)

- **MOD truncated samples.** Provisional, picked while planning: a `.mod` file shorter than its headers say, but holding the whole header and patterns (sample data cut short, common in files found online), opens with the missing bytes zero-padded; `mod_open_mem` never pads (`EINVAL`). Lives in `sdk/mod/mod.c`. Revisit if a real file sounds wrong.

## httpd (8.6b)

- **Top-level paths.** Provisional: a path at the top level other than `/sd` and `/sys` (e.g. `PUT /x`) answers 409 "/: no such folder", not 403. In `programs/sh/httpd/httpd.c`.
- **Missing page files.** Provisional: if `/sys/etc/httpd/page.css` or `page.js` is missing, the listing is served without them and a line is logged.

## Player spectrum (11.10c2)

- **Spectrum sync.** Provisional: the bars may look out of step with the sound, since the ring of fed frames is ahead of what is playing; a kernel call for the frames still queued would fix it. In `programs/wm/player/player.c`.
- **Games' first-guess numbers (9.4e).** Gravity table and key repeat delays (Drop), physics constants and thrust ramp (Lander), dive/fire timings and the S factor (Swarm), double-click 400 ms and drag feel (Solitaire) are untried guesses; nobody has played them on the board. Lives in `programs/games/<name>/*_rules.c` and `<name>.c`.
- **Lua `draw` has no automatic clear (9.17g1).** LÖVE clears the frame before `draw`; ours does not. Provisional: documented as a difference. Lives in `programs/lualib/game.so/`.
- **`game PATH` takes no script arguments (9.17g2).** `game PATH ARGS` could set `arg`; extra arguments are an error for now. Lives in `programs/wm/game/`.
- **A lent card's image/font deletes are dropped (9.17d).** If the holder never switched modes, those images stay on the card until `recover()`'s GUI mode switch (assumed to clear them, as for kshell). Lives in `programs/wm/wm/wm_lend.c` and `wm_card_write`.
- **Swallowed Enter KEY_UP (9.17e2).** After Ctrl+Enter, a release that never arrives could leave a stray swallowed KEY_UP. Lives in `sdk/game/game_backend.c`.

## Git (14.24)
- **A 48 KB program stack corrupts git's memory** (new objects' hex ids garbled; PSRAM stacks like 32 KB). Provisional: git's stack stays 32 KB. A kernel bug worth a task (stacks > 32 KB in `proc.c`?). `programs/sh/git/`.
- **Bare clone keeps `refs/remotes/origin/*`** (libgit2's behavior); `git commit` with nothing new still commits (lg2). Left as is.
- **`show-index` and `index-pack`** not tried on the board.
- **FatFs mtimes have 2 s resolution:** a pull changing a file within 2 s of its save with the same size would not reload in the IDE (`programs/wm/ide/ide_tabs.c`).

## Lua posix (5.2b)
- Pipes honor `O_NONBLOCK` since 18.14.1. Still unchecked: the IDE (`programs/wm/ide/ide_def.c:416`) sets the flag on its output pipe and now really gets it; `mail_net.c` and `ftp_job.c` keep their poll-first workarounds, now redundant.

## Game audio (9.17h)
- **Decoded samples are 2 bytes/sample in PSRAM:** a long MOD or MP3 loaded as a sound can hit ENOMEM (documented in `doc/game/audio.md`).
- **MP3 music stutter next to a busy game** is a check by hand.

## XM (16.39)
- Provisional (plan `plans/xm.md`): libxm's float math calls mapped to exported double functions in `sdk/xm/compat/xm_math.h` instead of adding float functions to the ABI (`sdk/symbols.txt`); length and seek by a 1000 Hz scan, accuracy to check by ear; interpolation and ramping on until the smoke measures the cost.

## Review fixes (16.11-16.26)
- **No board tests** for: `exit()` with a thread in stdio, empty-env spawn, `map_image` failure, forced eject with files open, concurrent `ace_ntp_sync`, zero-length TLS read, two threads writing one TLS socket, a CR LF terminal, a client hung mid-`WINDOW_CREATE`. Host or build checks only.
- **`ui_slider_value`/progress and `ui_scroll_value`** (a legal value of -1 or 0 cannot be told from an error): left unchanged; needs errno or an interface change (Andre's call).
- **`fetch` https to http:** refused with no flag (the user fetches the http URL). Add a flag if wanted.
- **`git remote -v`** still prints URLs with their token, as real git. `url_without_userinfo` has no host test.
- **telnetd** has no head deadline (only its 60 s login deadline); `httpd` has 10 s.
- **Flakes with no known cause** (seen once, dev of 184f05f): `gputest` `card_mode() == FC_MODE_TERMINAL` right after killing a card owner (the test now waits up to 1 s: `programs/tests/gputest/gputest.c`, after the SIGKILL); `test_git_net.py` setup "the board rebooted".

## GUI flicker (16.28)
- **Back buffers for app windows:** not done (Notepad's 560x360 window alone takes ~200 KB of the card's memory, and every open app would want one). Revisit if flicker remains after 16.28c-e. ui.md "GUI flicker (16.28)".
- **Expose after a scroll (16.28d):** the card reports covered source pixels as Exposes after an 0x2E; if the program scrolls again before the Expose arrives, the repaint lands at the old place. Provisional: accepted (needs a window partly covered or off the screen while scrolling fast); the next full repaint fixes it. Code: `sdk/ui/ui_paint.c`'s scroll helper.

## Palette file
- `sdk/ace.pal` has 256 entries (slots 16-255 black), since GrafX2 always has 256 slots. To be confirmed by Andre that GrafX2 now shows the 16 colors (COVERAGE "Checks by hand").

## Gopher GUI (17.1)
- **Window and worker sizes:** `gopherwin` opens at 640 x 400, its fetch thread has a 16 KB stack (plan `gopher-gui.md`); check on the board.
- **Bookmarks file:** `$HOME/.gopher-bookmarks`, `URL TAB title` per line, 100 at most (plan `gopher-bookmarks.md`); whether the terminal `gopher` reads it too is open.
- **`h` items** are copied to the clipboard until the web browser (17.5) can open them.
- **Image conversion on the UI thread** (17.1g, plan `gopher-images.md`): `img_convert` runs inside the `UI_IMAGE` callback; if a near-1-MP JPEG freezes the window too long on the board, move it to the worker.
- **`gopherwin.c` is ~900 lines** (plan: split past ~600). The item actions share the app state, so a split needs an interface: Andre's call.
- **Icons and the tiny5 font** (17.1h): the 12x12 type icons are taller than tiny5's 9 px lines, so `ui_view` shows them on lines of their own (provisional; `ui_view` inline rule, `programs/wm/gopherwin/gopher_icons.c`). A smaller icon set or icons sized to the font would fix it.
- **Stack peaks** (main 32 KB, worker 16 KB) and the conversion time of a near-1-MP JPEG are not measured (COVERAGE "Gopher window"). `marks_default_title` is not host-tested (it lives with UI code).

## Card protocol 7 (16.46a)
- The Ctrl+F12 smoke (WM log line per aspect change, none for the layout, input after the menu closes) was not done: Andre checks it by hand (COVERAGE "Checks by hand"). The WM's `recover("the card changed resolution")` on an info answer other than 640x480 is untested on the card.
- 16.46c: the WM asks for 848x480 when the info answer's `resolutions_single` bit 3 is set, and takes a refusal as two info answers (the second after the switch) showing another resolution; the card's free memory at 848x480 with many windows is unmeasured, and a later out-of-memory window is not covered. Untested on the card (the board's monitor is 4:3 here: `wm.t` ran at 640x480); Andre's hand check is in COVERAGE.

## Images (17.6)
- **Limits:** sources over 1 megapixel refused (`EFBIG`); 192 KB of image data per Markdown view; `max_h` 480 (plans `image-lib.md`, `md-images.md`). Revisit with 17.6a's figures.
- **Nearest color:** weighted RGB distance (2, 4, 3) (plan `image-lib.md`).
- **Tables:** images inside table cells keep `[alt]` (plan `md-images.md`).
- **Decoder cost:** `big.jpg` to 320x240 takes 1.2 s on the board (0.4 s decode); `mdview`, Help and `imgview` have 32 KB stacks (16 KB crashed Help), peak not measured (plans `md-images.md`, `imgview.md`).

- **Scaled decode (16.50):** CMYK and 16-bit variants are whatever the decoders do (not tried); a progressive JPEG between 0.4 and about 1.5 MP shows as a thumbnail-sized 1/8 preview (Andre chose preview over refusal; `sdk/image/image.c`). The old 1 MP limit above is replaced by `IMG_MAX_SOURCE_PIXELS` (50 MP) for JPEG and PNG; GIF, BMP and interlaced PNG keep 1 MP.

## Memory watch (16.52)
- **`memwatch` CSV** header starts with `#`, one-line form is `key=value` (provisional; `programs/sh/memwatch/memwatch.c`). The sh text for ENOMEM (an ABI interface: Andre's call) and the hunt itself are open (plan `ram-hunt`).
- **`soak.py` (`test/board/soak.py`, 16.52):** seven scenarios (spawn, files, fetch, sockets, net, threads, images), loopback only; default drift tolerance 2048 bytes (the idle noise is ~50; provisional). A full run found 0-20 bytes of drift, so the leak is not in these scenarios. Open: the `gui` scenario (needs a wm helper to open and close windows: Andre's approval) and the `idle` scenario; the leftovers are in the stash "queue: leftover of 16.52".

## Battery timing (16.66a)
- **The probe's `cat /sd/tests/bt.lua > /dev/null`** returned exit 1 in 5 of 20 runs but exit 0 by hand (intermittent, unexplained; `test/board/run.py --probe`).

## sbase crash (seen once)
- Exit 139 in one board run of `sbase fs boot` (2026-12-18), passed twice on rerun, not reproduced.

## FTP (17.2)
- **LIST times** are taken as UTC (servers mostly list in UTC; a server in local time shows shifted dates) (plan `ftp-parse.md`).
- **Data idle timeout** 30 s (plan `ftp-session.md`).
- **`ftpwin` sizes:** 760 x 440 window, 16 KB worker stack (plan `ftp-gui.md`); check on the board.
- **`files_fmt` moves to `sdk/util/fmt_util`** with the icons (Andre approved only the icons' move; same reason) (plan `ftp-gui.md`).
- **Remote browsing during a transfer** is refused (one worker, one session) (17.2c2).
- **Trace and login:** `ftp_set_trace` can only be set after `ftp_open`, so `ftp -v` cannot show the login (an open variant taking a trace FILE would fix it: an interface choice for Andre); `PASS ****` masking is untested (`sdk/ftp/ftp.h`).
- **Stack peaks:** `ftp` 16 KB not measured (`rom.cmake`); `ftpwin` 32 KB, main thread 5.4 KB while browsing, Connect dialog not measured.
- **`ftpwin` overwrite:** "Yes to all" needs custom message box buttons; upload into an existing server folder replaces files silently; the local pane's selection and scroll are not kept across the reload after a transfer (17.2c2/c3).
- **`ftpwin.t:70`** uses `export HOME=$PWD`, but `sh` has no `export` and `$PWD` is empty there: likely why the bookmark block of `ftpwin.t` fails (found in 17.1f, confirmed by the 2026-12-18 battery).

## Code block scroll (16.49)
- **Selection drag past a wide code block's left or right edge** does not scroll the block sideways (provisional; plan `md-code-scroll.md`, `sdk/ui/view/ui_view.c` `mouse_move`). No keys scroll a block sideways either.

## Test mode switch (16.55)
- **SIGTERM in the middle of the switch** is not verified beyond the board ending with test mode off (`test/board/run.py`, `Board.wait_boot`); the runner tries up to 3 times. Provisional.

## HTML tables (17.3d2)
- **`rowspan` counts as 1**: the cell takes one row and the rows below get an empty cell where it would reach (provisional; plan `html-model.md`, `sdk/ui/view/view_html.c`).

## Link clock (16.5a)
- **Card `rx_overruns` not read** during the sweep; prompt A (card DMA receive) would likely raise the usable clock. Provisional: stay at 1200 kHz (`kernel/gfx/gfx_clock.c`).

## Card drawing commands (16.5b)
- `test_ui_drag` failed on the untouched HEAD too (`test_tree_auto_expand` / `sel_is`, at a different line from build to build); not touched by 16.5b. Look at it: `sdk/ui/test/test_ui_drag.c`.

## Timed receive test (ipc.t:5)
- `mqtest` now times the receive on CLOCK_MONOTONIC (1bcb6f8); a clock step (NTP) during the 300 ms wait is the inferred cause, not seen. Watch the next full battery; if `ipc.t:5` still fails, the cause is elsewhere (`programs/tests/mqtest/mqtest.c`).

## Web browser (17.5)
- Load stages (connect, TLS, first byte) come from `http_req.on_trace`'s `* ` notes, so lookup and connect are one number. Provisional; if it proves fragile, an `on_stage` callback in `http_req` is an interface change for Andre. Where: plan `web-browser` 17.5c1, `programs/wm/web/web_load.c`.
- Image requests share the cookie jar (under a mutex). Provisional (some sites need cookies for images; trackers aside). Where: plan `web-browser` 17.5c2/d.

## HTML forms (17.3f)
- Two radio groups interleaved on one line overlap their panes (one pane per (form, name), at the bounding box of its radios), so the earlier group's radios may not take the mouse.
- Moving the children on every scroll step repaints them; the look and the speed on the board are unchecked (COVERAGE "HTML forms (17.3f)").
- Host-test objects in `kernel/build/host/obj` were never rebuilt after a header change (make's `-include` pattern skipped the dot-leading `..__sdk` names): fixed in `test/host.mk`, which probably explains the test_gopher_md that ate memory (a struct of the old size).

## E-mail (17.4)
- **Mail asked for UID 0** (18.16.9): seen once, on the first sync of a modified build against a demo server; the pane stayed on "Loading...". Not reproduced in 20 first-sync tries with injected clicks: `show_message`, `net_submit` and the worker all had the right UID. Cause unknown. Now a BODY job for UID 0 fails with a stderr line (`mail: BODY job for UID 0 in ...`) and the status line says so (`mail_net.c` `do_body`, `mail.c` `on_result`). If it shows up again, suspect memory corruption: compare the threads' stack use.
- The 8.18 sizes (500 headers per folder, 1 MB per part, 6 MB attachments) are unmeasured guesses.
- The `mail` program's stack (32 KB, as 8.18) is unmeasured.
- Draft replacement without UIDPLUS finds the old copy by `UID SEARCH HEADER Message-ID`.
- `imap_append` sends the message in one `mconn_send` (no chunking): a very large attachment draft is held whole in memory (the composer's 6 MB cap bounds it).

## RSS reader (17.14)
- An undefined entity (`&nbsp;` in raw XML) ends the parse; the items before it are kept and `error` names the line. Provisional; the fix if real feeds do it is a pre-pass mapping HTML entity names to numeric ones. Where: plan `rss-lib` 17.14a, `sdk/rss/rss.c`.
- Namespaced fields are matched by their conventional prefixes (yxml does not resolve namespaces). Where: `sdk/rss/rss.c`.

## Guardian news (17.16)
- 17.16 assumes 17.15 vendors cJSON as `sdk/cjson/` with recipe `ACE_CJSON`; if 17.15's plan names it otherwise, follow 17.15. Where: plan `news`.
- The test hook `NEWS_API_URL` (env var) replaces the API base URL for the board test. Where: plan `news` 17.16b, `programs/wm/news/news.c`.
- Answers capped at 1 MB, 20 articles cached, 30 headlines a page: unmeasured. Where: plan `news`.

## CHIP-8 (14.27)
- XO-CHIP's 128-bit audio pattern is approximated by one held square wave at (4000 * 2^((pitch-64)/48)) * (bit transitions in the pattern / 2) / 128 Hz, because the game library's samples don't loop. Real playback would need a looping sample or a raw PCM call in `game.h` (an interface change). Where: plan `chip8-front` 14.27c, `programs/wm/chip8/chip8.c`.
- Per-ROM settings live in a folder index `chip8.txt` (`FILE MODE IPF QUIRKS TITLE`), our own small format instead of the community ROM database. Where: plan `chip8-picker` 14.27d, `programs/wm/chip8/chip8_index.c`.
- SUPER-CHIP flags (FX75/FX85) are kept for the session only, not saved to a file. Where: plan `chip8-core` 14.27b.

## Frotz (14.28)
- The lower window's history is capped at 2000 wrapped lines (counted at the current width), oldest paragraphs dropped first. Where: plan `frotz-screen` 14.28c, `programs/wm/frotz/zscreen_text.c`.
- Story titles come from a folder index `zcode.txt` (`FILE TITLE...`), our own format, not read from the story (Z-code has no title field; Blorb's iFiction metadata is not parsed). Where: plan `frotz-picker` 14.28e, `programs/wm/frotz/zcode_index.c`.
- Save/Restore/Restart menu items type the game's own command into a pending input line rather than calling the core directly. Where: plan `frotz-window` 14.28d, `programs/wm/frotz/frotz.c`.

## Shared libraries (16.58)

- A library named without a path is looked up only in `/sys/lib` (the ROM), so a library of your own cannot be installed on the SD card yet: it would need its path as soname (an option on `ace_library`?). Andre's call. Where: `kernel/loader/` (name lookup), `sdk/ace-program.cmake` `ace_library`.

## Later bugs (section 18, planned 2026-12-20)
- Provisional picks in the plans, to confirm on screen: the text themes' starting colors (plan `text-themes`, 18.7.1a); CP/M programs on B:-D: find their overlays through a "retry on the program's own drive" open (plan `cpm-drives-software`, 18.8.1), which DEVELOP records here with its place in the code.

## CP/M: files found on the program's drive (18.8.1)
- Provisional. `_ace_open` (`programs/sh/cpm/runcpm/disk.h`, called from `cpm.h` F_OPEN): an open that fails on the default drive (FCB drive 0 or the default drive named: WordStar and SuperCalc name it) is retried on the drive the program was loaded from (`ace_prog_drive`, set in `_ccp_search`), and the FCB's drive is left set to it. Needed because the start drive is E: and the programs' overlays and data are on A:-D:. Risks: a program that probes for a file on E: to decide whether to create it may find the same name on the ROM drive. Hi-Tech C is the exception that is not covered: its driver and `$EXEC` name `A:` themselves, so its files are all on A:. Confirm by using the programs.

## Wiki pictures and view loading (17.15e, 18.16.5)
- **The view's 192 KB picture budget.** `wiki Cat` asks for 7 pictures and 2 stay `[alt]` (ENOSPC). Provisional: leave it; smaller boxes or a bigger budget is a `ui_view` decision (`sdk/ui/view/`).
- **Open sockets are not counted.** The 24 sockets / 40 files split cannot be sized from a measurement until `net_sock_open`/`net_sock_close` count them (`kernel/net.h`).
- **`ui_view_load_html` memory (18.16.5a).** The load copies the text, so old page + copy + new page are in memory at once (a 1 MB page failed with ENOMEM once in `uitest`); `ui_exit` with a job pending leaves the pending count stale (`sdk/ui/view/view_worker.c`; no program does that). Install and destroy block for up to one relayout (18.16.5b).
- **wiki's JSON parse and clean stay on the main thread** (0.8 s on Brazil): the next suspect if the 18.11.1 hang returns.
- **The view worker's 32 KB stack with pictures (18.16.6, 18.16.7).** `img_convert` runs there for mail, mdview, Help, wiki, web, rss, news, gopherwin and gemini; JPEGDEC and spng allocate on the heap and the board tests passed, but huge images were not tried (`wiki.t` and `web.t` do not load big pictures). Provisional: keep 32 KB (`STACK_BYTES` in `view_worker.c`); raise it if a decode faults.

## Usenet and NNTP (17.20)
- **Port 563 is implicit TLS for every `mail_conn` user.** `doc/developer/lib-mail.md`'s IMAP and SMTP paragraphs still say "any other port is plain"; an IMAP or SMTP server on 563 would now start with TLS (unlikely). Provisional: leave it; fix the paragraphs when `lib-mail.md` is next touched (`mconn_implicit_tls`, `sdk/mail/mail_conn.c`).
- **Quoted lines render as `>> text`** (no space between markers). Fine for `ui_view`; not checked on the card (`programs/wm/usenet/article.c`).
- **Group tree on a real server (17.20e).** Download time and size of a full list unknown; on the board with 40,000 fake groups reading the saved list took 1.8 s, opening 8,000 children 0.47 s, filtering 0.64 s. Provisional: whole list in memory (one buffer plus a pointer per name); `OPEN_ALL_MAX` 100 (a filter with fewer matches opens every branch). Check against a real list (~100k groups?) for RAM (`programs/wm/usenet/grouplist.c`, `usenet_sub.c`).
- **`usenet`'s 40 KB stack and peak heap are not measured**; the whole reading flow and posting against a real server are hand checks (COVERAGE).

## CP/M games on the ROM drives (18.8.2a)
- **CatChum started from E: does not find `CATCHUM.DAT`** ("CatChum not configured", "Unable to link to CATCONF.COM"): the retry in `_ace_open` (previous section) does not cover how it looks for it. Started from D: it runs (docs say so). Andre's call on the emulator.
- **Ladder writes high scores to `LADDER.DAT` on read-only D:** after a game; not tried.


## CP/M slow speed (18.8.6)
- Provisional: the Start menu's `CP/M (slow)` runs `cpm -m 4` (`programs/etc/start.menu`), about an eighth of flat out, not yet tried with CatChum. `-m` takes 1 to 20.
