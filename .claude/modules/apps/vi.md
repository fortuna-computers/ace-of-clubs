# vi

Built-in application. See [design.md](../../design.md) for the overview.

- `/sys/vi` is **neatvi** (Ali Gholami Rudi, ISC licence; https://github.com/aligrudi/neatvi), upstream commit `cdc7612` (2026-12-04), copied into `programs/vi/` and built like any program folder (`main/rom.cmake`, warnings off with `program_cflags_vi -w`, 32 KB stack in PSRAM). Plain ANSI escapes, no curses; its own regex; UTF-8; syntax highlighting from `conf.h`; options from `EXINIT` or `$HOME/.neatvi` (`HOME` is unset today, so only `EXINIT`).
- Left out: `cmd.c` (`:!`, filters, `:r !cmd`, `:w !cmd`, the `ec` helper: fork/exec/pipe), `lsp.c` and `json.c` (language-server client), `stag.c` (a separate tool). `ace_port.c` stubs `cmd_*` (message "shell commands are not supported here") and `lsp_*` (not connected).
- Patches, each marked `Ace of Clubs` in a comment: Ctrl-Z does nothing (no job control); `lbuf.c` starts a new change set when a file is loaded, or the first change didn't count as a modification and `:q` dropped it (upstream bug, also on Linux; worth reporting upstream).
- What it needs from the kernel: termios with `ISIG` off (Ctrl-C acts as Esc) and `ICRNL` (Enter as `\n`), `ioctl(TIOCGWINSZ)`, `ftruncate` (it saves in place: write, then truncate).
- Keys: Page Up / Page Down (`ESC[5~` / `ESC[6~`, with or without `;modifiers`) push back Ctrl-B / Ctrl-F in `vi_readiseq` (marked patch); other `ESC [ n ~` sequences are still skipped.
- Updating: copy the same file list from a newer upstream, then re-apply the marked patches.

## Open questions

- `:!` and filters through `posix_spawn` + pipes (rewrite `cmd.c`); filters need reading and writing a child at once (`poll` on pipes, there since 6.4).
- Wide lines and non-ASCII text on the graphics card's terminal not checked.
