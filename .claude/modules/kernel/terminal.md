# Terminal and input

Part of the kernel. See [design.md](../../design.md) for the overview.

- The kernel provides an abstract terminal, like a Linux TTY. At first it is UART0 (the DevKit's "UART" USB port, `make serial`); debug logs go elsewhere, to the native USB console (`make monitor`); later it can be a virtual console (Alt+F1 / Alt+F2) or an xterm-like GUI window.
- Input depends on the video mode: in serial terminal mode it is bytes on UART RX; in GUI mode, keyboard and mouse events arrive over SPI and go straight to the GUI application; in games mode (tentative) they go straight to the game.

## TTY driver (`kernel/drivers/tty/`)

Three layers:

1. **Backend**: moves bytes. Ops table `tty_backend_t { name, write }`; it pushes received bytes up with `tty_input()`. Only `tty_uart.c` (UART0, 115200 8N1, an RX task at priority 5) exists. Private interface in `tty_backend.h`.
2. **Core + line discipline**: one `struct tty` per terminal. `tty_ldisc.c` (pure C) does canonical-mode editing (Enter, Backspace/DEL, Ctrl-U, escape sequences dropped, UTF-8 text with Backspace erasing a whole character, via `utf8.h`) and echo, Ctrl-C and Ctrl-D; `tty_queue.c` (pure C) is the 1 KiB input ring, with a bitmap marking end-of-file slots. `tty_write` sends output in chunks of up to 128 bytes. `tty.c` adds locking: one mutex for state and output, one so a single reader waits at a time, and a binary semaphore that wakes the reader.
3. **Public API** (`kernel/drivers/tty.h`): `tty_init`, `tty_get(number)`, `tty_read(tty, buf, len, timeout)` (returns `ssize_t`: bytes read, 0 for end of file, `TTY_TIMEOUT` (-1) when the timeout runs out), `tty_write`, `tty_set_mode`/`tty_get_mode` with `TTY_CANONICAL | TTY_ECHO` (default both), `tty_set_foreground(tty, pgid)`/`tty_get_foreground(tty)` and `tty_set_interrupt_handler(fn)`.

**Ctrl-C.** The TTY holds a foreground process group as a plain number (0: none) and never includes `proc.h`; `proc_init` installs the handler (`proc_kill_group(pgid, PROC_EXIT_INTERRUPTED)`). kshell sets it around `proc_wait` for a foreground program; programs set it with `tcsetpgrp` (the shell, per pipeline). While it is set, 0x03 in either mode echoes `^C\r\n` (even with echo off), drops the half-typed line and the unread input, and the handler runs from the input task, outside the TTY lock, before the bytes after Ctrl-C are handled, so they go to whoever has the terminal next (kshell). `proc_kill` may block that input task up to 2 s. With no foreground group, 0x03 is a plain byte (raw mode passes it, canonical ignores it): kshell's own editor cancels its line on it. Later, syscalls map file descriptors 0/1/2 onto it.

**Ctrl-D** (canonical mode only; in raw mode it is a plain byte). As on Unix: the half-typed line goes to readers without a `\n`, followed by an end-of-file mark (one queue slot, flagged in a bitmap); nothing is echoed. A read that meets the mark right after text without `\n` takes the mark along, so `ab` Ctrl-D reads as `ab`; met first, the mark is taken alone and `tty_read` returns 0. So Ctrl-D on an empty line is end of file, once per Ctrl-D: the next read waits again (newlib keeps its own EOF flag until `clearerr`). Text plus mark go in all or nothing (bell if the queue is full); Ctrl-C drops a pending mark with the rest of the input. Process stdin (`proc_stdio.c`) returns the 0 to newlib, so `fgets` returns NULL; the clock's prompt takes it as an empty answer.

**Mirror** (`CONFIG_TTY_MIRROR`, `menuconfig` → Ace of Clubs TTY, on by default): every chunk a TTY receives (`<`) or sends (`>`) is logged on the debug console as escaped text, e.g. `tty0 < "hi\x7f!\r"`. Input is logged as it arrives; output is gathered and logged one terminal line at a time (at `\n`, every 64 bytes, and before input is logged or a reader waits, so a prompt shows up), so typed echo appears as one line: `tty0 > "ls\r\n"`. It lives in the core (`mirror()` in `tty.c`, escaping in `tty_escape.c`), so it covers every backend. Why: follow a terminal session (e.g. the video card's) from the USB port without being at the terminal.

**Debug USB input** (`CONFIG_TTY_USB_INPUT`, on by default): bytes received on the debug console (native USB-Serial-JTAG) go to tty0 through `tty_input()`, as if typed on the UART. With the mirror on, the replies come back on the same port, so kshell can be driven from the host for automated testing, e.g. `stty -F PORT raw -echo; cat PORT > log &; printf 'ls\r' > PORT`. `kernel/tools/kshell-drive.sh "ls" "ps"` does this and prints the mirror lines. It lives in `tty_usb_input.c`; it installs the USB-Serial-JTAG driver and switches the console (logs, printf) to it (`usb_serial_jtag_vfs_use_driver`). A debug aid: if it fails to start, the UART terminal still works. Checked on the board.

**Window size** (task 3.3.37). The terminal's size lives in `tty.c` as one word (rows << 16 | cols), shared by all TTYs since they share the one terminal; 24x80 until told. `tty_input` takes size reports (`ESC [ 8 ; rows ; cols t`, parsed by the pure `tty_report.c`) out of the input before the line discipline, in every mode, and logs the new size. `tty_init` asks with `ESC [ 18 t`; the graphics card also reports on its own (see its `.claude/modules/terminal.md`). The UART RX task, when a chunk ends inside an escape sequence (`tty_report_incomplete`), waits up to 20 ms for the rest, so a report or a key sequence reaches the TTY whole; a bare Esc costs that wait. Programs read the size with `ioctl(TIOCGWINSZ)` (`proc_termios.c`). No SIGWINCH.

**Programs' terminal modes** (termios, `proc_termios.c`): `ICANON` → `TTY_CANONICAL`, `ECHO` → `TTY_ECHO`, `ISIG` → `TTY_SIGNALS` (off: Ctrl-C is a plain byte even with a foreground group), `ICRNL` → `TTY_CRNL` (raw mode delivers Enter's `\r` as `\n`, echoed `\r\n`; provisional, OPEN_QUESTIONS), `VMIN`/`VTIME` → `tty_set_timing`. All four flags are in `TTY_DEFAULT_MODE`; kshell's editor uses mode 0.

Not in the TTY: ANSI escape interpretation (the terminal emulator at the far end does it), job control and signals beyond Ctrl-C, keyboard/mouse in GUI or games mode.

Tests: `make test` in `kernel/` runs the line discipline and queue tests on the host.

## Open questions

- See `.claude/OPEN_QUESTIONS.md` for the provisional input-handling choices.
- A kshell command to turn the mirror on and off at runtime.
- The kshell rewrite (task 13.1, planned) removes `TTY_KSHELL` and `tty_show`/`tty_is_shown`/`tty_wait_shown` with the hidden-write waits: kshell gets its own polled console (see [kshell](kshell.md) "Rewrite").
- The video card's TX and the USB bridge both drive U0RXD (GPIO44): typing from both at once can't work. Wiring kept as is for now; options were a separate UART for the card (UART1) or typing from one side at a time.
- Line history and arrow-key editing: a readline-style library for the shell, not the TTY.

Related: [kshell](kshell.md) and [shell](../apps/shell.md) (both talk to the terminal), [drivers](drivers.md) (graphics card), [GUI](../apps/gui.md).
