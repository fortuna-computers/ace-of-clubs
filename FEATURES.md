# Ace of Clubs: feature list

A high-level checklist of what the system does, for knowing what exists and for
testing it by hand. One item per program or per kernel feature; the details
are in `doc/` (follow the links in `doc/README.md`). Tick `[x]` as you test.

## 1. Hardware and boot
- [ ] ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM) boots to `init`, then `sh` on the UART
- [ ] Graphics card (Pico 2) over SPI: VGA picture, USB keyboard and mouse
- [ ] Graphics card terminal mode (text console when no window manager runs)
- [ ] microSD card (SD mount, eject, partitions, format)
- [ ] Battery-backed clock (DS1307): time kept across power-off
- [ ] Temperature sensor
- [ ] I2C bus
- [ ] Audio output (I2S): speaker on/off, headphones
- [ ] Two USB ports: serial terminal (UART) and debug console
- [ ] BOOT button enters kshell
- [ ] Boot session choice (`init.session`: `wm` or `sh`)

## 2. Kernel
- [ ] Processes: ELF loader, one process each, own memory, fds, environment and current directory
- [ ] Program loading from `/sys` (ROM) and `/sd`
- [ ] `#!` scripts and the executable bit (`chmod +x`)
- [ ] Threads (pthreads, C11 threads)
- [ ] Signals and Ctrl-C (stop a program, forced stop of busy ones)
- [ ] Crash handling (CPU fault in a program kills only that program)
- [ ] Memory: per-process heaps, leak reclaim on exit, memory info
- [ ] Dynamic loading of `.so` modules (`dlopen`)
- [ ] File system layer: ROM disk (`/sys`), FAT on the SD card (`/sd`), virtual volumes
- [ ] File descriptors, pipes, redirection, `poll`/`select`
- [ ] Terminal layer: termios, raw mode, window size, job of the foreground program
- [ ] Pseudo-terminals (`openpty`)
- [ ] Message queues (`mqueue`)
- [ ] Services: `init` keeps, starts, stops, restarts services; logs in `/sd/var/log`
- [ ] Settings store (`system.conf`, ROM defaults plus `/sd/etc/system.conf`)
- [ ] Clock: time zone/UTC offset, set from NTP or the DS1307
- [ ] Audio mixer: master volume (saved), beep, synth channels, PCM streams
- [ ] Networking: Wi-Fi (scan, connect, status)
- [ ] Sockets (TCP/UDP), DNS (`getaddrinfo`)
- [ ] TLS client (`ace/tls.h`)
- [ ] NTP time sync
- [ ] kshell: kernel monitor that freezes the computer (see 3)
- [ ] Program ABI (syscalls) used by the SDK

## 3. kshell (BOOT button or `kshell`)
- [ ] Enter and leave (`exit`), runs while everything else is frozen
- [ ] Line editor with history kept between visits
- [ ] Files: `ls cat catb cd pwd mkdir rmdir rm cp mv write edit`
- [ ] SD card: `mount eject part format sd sdr`
- [ ] Memory: `ram wram mmap heap`
- [ ] Processes: `ps kill tasks`
- [ ] Graphics card and audio: `gpu`, `audio` (tone, speaker, volume, tests)
- [ ] Boots into kshell if `init` cannot start

## 4. Shell (`sh`) and POSIX programs
- [ ] `sh`: line editor, history, quoting, variables, `$?`, parameters, comments
- [ ] `sh`: pipes, redirection (`<`, `>`, `>>`), `;`, background `&`
- [ ] `sh` built-ins: `cd pwd exit shift set unset jobs kshell alias unalias`
- [ ] `sh`: aliases and `.shrc`
- [ ] `sh`: PATH lookup, execute bit, exit codes 126/127
- [ ] sbase tools (about 40): `echo true false cat ls pwd mkdir rmdir rm cp mv touch head tail wc grep sed sort uniq cut tr tee od cmp basename dirname date sleep printf test env printenv which find xargs du seq strings tar chmod`
- [ ] `vi` (neatvi editor)
- [ ] `lua` (Lua 5.5): interpreter, scripts, `require`
- [ ] Lua modules: `posix`, `ace`, `socket`, `ssl`, `ui`, `game`
- [ ] `gzip` and `gunzip`

## 5. System and shell applications
- [ ] `init`: boot, services, session choice
- [ ] `service`: list, status, start, stop, restart
- [ ] `config`: get, set, unset, list settings
- [ ] `halt` and `reboot`
- [ ] `wifi`: scan, connect, status, on/off
- [ ] `ntp`: set the clock from the network
- [ ] `host`: DNS lookup
- [ ] `ping`
- [ ] `nc`: TCP/UDP client and listener
- [ ] `telnet` client
- [ ] `telnetd`: telnet server
- [ ] `httpd`: HTTP file server (browse, upload, rename, delete, drag and drop)
- [ ] `ssh` client (password login)
- [ ] `git`: init, add, commit, status, log, clone, fetch, pull, push over HTTPS
- [ ] `fetch`: HTTP/HTTPS download
- [ ] `gopher` client
- [ ] `i2c`: scan and register access
- [ ] `beep`
- [ ] `play`: WAV, MP3, MOD in the shell
- [ ] `volume`: show and set the master volume
- [ ] `mq`: message queue tool
- [ ] `screenshot` of the card's screen (also from the PC, `kernel/tools/screenshot.py`)
- [ ] `ace-upload.sh` upload from the PC to the board

## 6. Window manager (desktop)
- [ ] Menu bar, Start menu (from `start.menu`, with user additions in `/sd/etc/start.menu`)
- [ ] Windows: title bar, move, resize, minimize, maximize, close, focus, raise
- [ ] Four virtual desktops (Alt+1..4, move windows with Alt+Shift+1..4)
- [ ] Alt+Tab switcher
- [ ] Windows menu (list, move to desktop)
- [ ] Wi-Fi menu (status, Configure...)
- [ ] Volume control in the bar (slider, speaker switch)
- [ ] Clock and calendar drop-down
- [ ] Shared clipboard (copy, cut, paste)
- [ ] Themes (classic, dark, high-contrast), background
- [ ] Hung program handling (Ctrl+Alt+W), quit WM (Ctrl+Alt+Backspace)
- [ ] Full-screen hand-over to games
- [ ] F10 keyboard access to the menus

## 7. GUI applications
- [ ] `term`: terminal in a window (scrollback, selection, mouse reports)
- [ ] `wificonf`: Wi-Fi configuration window
- [ ] `settings`: background, appearance, processes page
- [ ] `calc`: standard and programmer calculator
- [ ] `synth`: play notes from the keyboard
- [ ] `player`: WAV, MP3 and MOD with spectrum
- [ ] `notepad`: plain-text editor
- [ ] `ide`: projects, code editor, Play, Settings, Git menu
- [ ] `pixed`: 16-color FVB pixel editor
- [ ] `hexedit`: view and edit file bytes
- [ ] `i2cgui`: scan the I2C bus, read and write registers
- [ ] `files`: file manager (browse, open, copy, rename, delete)
- [ ] `mdview`: Markdown viewer
- [ ] `help`: browse this documentation
- [ ] `game`: run a Lua game

## 8. Games (`/sys/games`)
- [ ] Snake
- [ ] Drop
- [ ] Lander
- [ ] Swarm
- [ ] Solitaire
- [ ] Game library: windows and full screen, paced double buffering, sound (beep, synth, MML, samples, music files)

## 9. Program SDK (for writing programs)
- [ ] Build with make and CMake (`sdk/`)
- [ ] POSIX and standard C headers (stdio, stdlib, string, unistd, dirent, time, socket, etc.)
- [ ] Ace headers: `ace.h`, `ace/audio`, `config`, `fs`, `gpu`, `i2c`, `mem`, `ntp`, `path`, `proc`, `sd`, `sys`, `tls`, `tty`, `utf8`, `wifi`
- [ ] Service manager API (`service.h`)
- [ ] Readers: WAV, MP3, MOD, audio file
- [ ] Libraries: zlib, libgit2, libvterm, md4c, regex, Monocypher
- [ ] GUI: `wm_client.h`, widget library `ui.h` (labels, buttons, text, lists, trees, tabs, split, dialogs, file/font dialogs, code editor, hex view, Markdown view, terminal widget)
- [ ] Lua GUI binding (`ui.so`)
- [ ] Examples in `doc/developer/examples/` (checked by `make examples-test`)

## 10. Documentation and tooling
- [ ] `doc/` user, developer, game and internals pages, readable in the Help app
- [ ] Host unit tests (`make test`)
- [ ] Board test battery (`make board-test`)
