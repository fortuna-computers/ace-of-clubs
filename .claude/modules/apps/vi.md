# vi

Built-in application. See [design.md](../../design.md) for the overview.

- `/sys/sh/vi` is **neatvi** (Ali Gholami Rudi, ISC licence; https://github.com/aligrudi/neatvi), upstream commit `cdc7612` (2026-12-04), copied into `programs/sh/vi/` and built like any program folder (`main/rom.cmake`, warnings off with `program_cflags_vi -w`, 32 KB stack in PSRAM). Plain ANSI escapes, no curses; its own regex; UTF-8; syntax highlighting from `conf.h`; options from `EXINIT` or `$HOME/.neatvi` (`HOME` is unset today, so only `EXINIT`).
- Left out: `cmd.c` (`:!`, filters, `:r !cmd`, `:w !cmd`, the `ec` helper: fork/exec/pipe), `lsp.c` and `json.c` (language-server client), `stag.c` (a separate tool). `ace_port.c` stubs `cmd_*` (message "shell commands are not supported here") and `lsp_*` (not connected).
- Patches, each marked `Ace of Clubs` in a comment: Ctrl-Z does nothing (no job control); `lbuf.c` starts a new change set when a file is loaded, or the first change didn't count as a modification and `:q` dropped it (upstream bug, also on Linux; worth reporting upstream).
- What it needs from the kernel: termios with `ISIG` off (Ctrl-C acts as Esc) and `ICRNL` (Enter as `\n`), `ioctl(TIOCGWINSZ)`, `ftruncate` (it saves in place: write, then truncate).
- Keys: Page Up / Page Down (`ESC[5~` / `ESC[6~`, with or without `;modifiers`) push back Ctrl-B / Ctrl-F in `vi_readiseq` (marked patch); other `ESC [ n ~` sequences are still skipped.
- Updating: copy the same file list from a newer upstream, then re-apply the marked patches.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- Note (9.2.19c4): `sdk/regex/` holds a second, unchanged copy of neatvi's `regex.c`/`regex.h` (renamed symbols, for the code editor's vi mode); a later task may make `/sys/sh/vi` use it.
- **2026-12-05, `vi` is neatvi (task 3.3.38).** Ali Gholami Rudi's neatvi (ISC), upstream `cdc7612`, in `programs/sh/vi/` with marked patches (no `poll`, Ctrl-Z does nothing, the first-change bug), built with warnings off. Chosen over toybox's `vi` (in toybox's unreviewed `pending/`) for a complete, maintained editor. `:!` and filters are dropped for now (stubs in `ace_port.c`; later with `posix_spawn` + pipes), and so is the LSP client. Task 3.4 (nano-sized editor) counts as done by `vi`; the IDE (9.5) picks its own editor later. Andre's choices.
- **2026-12-08, PgUp/PgDn in `vi`.** neatvi skipped every `ESC [ n ~` sequence; `ESC[5~`/`ESC[6~` (with or without modifiers) now act as Ctrl-B / Ctrl-F (one screen minus a line), like the arrows' Ace-port mapping.

## Open questions

- `:!` and filters through `posix_spawn` + pipes (rewrite `cmd.c`); filters need reading and writing a child at once (`poll` on pipes, there since 6.4).
- Wide lines and non-ASCII text on the graphics card's terminal not checked.
