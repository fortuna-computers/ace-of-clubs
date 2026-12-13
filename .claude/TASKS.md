# Tasks

The roadmap: milestones in a rough logical order. `→ needs` marks a dependency on another milestone.
`.claude/STATUS.md` says which milestone is current. Each section is a table: Task (its number written in the text, not a Markdown ordered list, whose numbers viewers hide or renumber), Planned (✅ linking to the plan file in `.claude/plans/`), Implemented (✅ when done or dropped) and Effort (S/M/L, set when a plan is written, left empty once implemented; split tasks as `a: M, b: L`); task numbers never change and tasks are never removed (one exception: the 2026-12-05 reorganization, see DECISIONS). Done tasks move to `.claude/DONE.md` under the same section heading (whole sections once all are done); open tasks stay here.

Keep rows short (one or two lines: what, plan file, dependency). History, settled points and open questions go in the plan, the module file or `.claude/TASK_NOTES.md` (long original row texts, by task number; not read at session start).

Suggested path: `1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9`. 10 and 11 fit anywhere (11 waits for the audio kit); 13 follows 3.
kshell is frozen (DECISIONS 2026-12-05): bug fixes and only the small hooks other tasks need; anything that would grow it goes to the shell (3).
Track B (hardware) runs in parallel.
Decisions that need a full interview when reached: **9.0.3** (GUI IPC; interviewed and planned 2026-12-07).

## Track A: software

### 16. Bugs and improvements

Fixes and workflow improvements that don't belong to a milestone. Take them any time; they come before new milestone work when they unblock it.

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 16.1 Faster development tasks: `boot.t` stops listing `/sys/tests`, a code map for the WM. | ✅ | ✅ |  |
| 16.2 Bug: a label does not erase its old text when the text changes. |  | ✅ |  |

### 1. Housekeeping

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 1.5 Possible: Espressif QEMU to run the firmware without the board. |  |  |  |
| 1.6 exFAT: read cards of 64 GB and up (`FF_FS_EXFAT`). |  |  |  |
| 1.7 Move shell programs to `/sys/sh` and GUI programs to `/sys/wm`, both on the PATH. |  |  |  |

### 3. Shell → needs 2

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 3.5 Small binutils: `readelf`, `nm`, `size`, `strings`. |  |  |  |
| 3.10 Shell message of the day and a `help` command. |  |  |  |
| 3.11 Terminal scrollback with Shift+PageUp/PageDown. |  |  |  |
| 3.12 Mouse reports reaching terminal programs through our TTY. |  |  |  |

### 3.6 kshell back to a monitor

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 3.6 Move kshell's file commands to coreutils. |  |  |  |

### 5. Lua C modules → needs 4

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 5.2 Later: Lua bindings for gpu, audio, i2c. |  |  |  |

### 6. Processes, part 2 → needs 2

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 6.4 `poll()` and `select`. |  | ✅ |  |

### 15. Terminal emulation → needed by 8.12, 9.3

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 15.1 Port libvterm into `sdk/vterm/`. | ✅ | ✅ |  |
| 15.2 Test program that feeds escape sequences to libvterm. | ✅ | ✅ |  |
| 15.3 Pseudo-terminals (`openpty`), so a terminal emulator can run `sh`. | ✅ | ✅ |  |

### 8. Networking → needs 2.3 (fds), 6.4 (`poll`), 7 (config)
Listed in working order (reorganized 2026-12-06, DECISIONS); numbers stay as first given.

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| **Step 1, getting online** | | |  |
| 8.1 Wi-Fi in the kernel: station mode, DHCP, DNS. |  | ✅ |  |
| 8.8 BSD sockets for programs. | ✅ | ✅ |  |
| 8.2 `wifi` command: scan, connect, status, off. | ✅ | ✅ |  |
| 8.14 `ping`. | ✅ | ✅ |  |
| 8.13 Lua `socket` module (LuaSocket port). | ✅ | ✅ |  |
| **Step 2** | | |  |
| 8.4 `nc` and `host`. | ✅ | ✅ |  |
| **Step 3** | | |  |
| 8.3 NTP to correct the DS1307's drift. | ✅ | ✅ |  |
| **Step 4** | | |  |
| 8.9 `telnet` client. | ✅ | ✅ |  |
| **Step 5** | | |  |
| 8.5 curl-like `fetch`, plain HTTP. | ✅ | ✅ |  |
| 8.10 Full-screen gopher client. | ✅ | ✅ |  |
| **Step 6, encryption** | | |  |
| 8.11 TLS for programs (mbedTLS) and HTTPS in `fetch`. | ✅ | ✅ |  |
| 8.17 Lua `ssl` module over TLS. | ✅ | ✅ |  |
| 8.12 SSH client: a crypto (`ssh-crypto.md`), b protocol (`ssh-proto.md`), c program (`ssh-client.md`). | ✅ |  | a: M, b: L, c: M |
| **Maybe, later** | | |  |
| 8.6 Telnet server or file transfer over HTTP. |  |  |  |
| 8.7 SSH server. |  |  |  |
| 8.15 Resolver config file (DNS servers, static hosts). |  |  |  |
| 8.16 `traceroute`, on raw sockets. |  |  |  |

### 9. GUI → needs 9.0

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 9.0 Prerequisites: |  |  |  |
| &nbsp;&nbsp;&nbsp;9.0.1 Graphics card protocol module over `gpu`. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.2 Keyboard and mouse events (covered by 9.0.1). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.3 Client to window-manager IPC. | ✅ | ✅ |  |
| 9.1 Window manager. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.1.1 Menu bar with the focused window's menus; theme in `[wm]` keys. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.2 Start menu, clock and Wi-Fi icon on the bar. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.3 Minimize, maximize, Alt+Tab, window list. | ✅ | ✅ |  |
| 9.2 Widget library. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.1 Core: windows, widgets, event loop, theme. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.2 Label. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.3 Button. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.4 Check box and radio button. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.5 Text field. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.6 Scrollbar. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.7 List box. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.8 Drop-down. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.9 Popup (context) menu. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.10 Group box, image, progress bar. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.11 Text area. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.12 Dialogs: modal windows, message box, input box. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.13 Clipboard in the WM, with copy/cut/paste in text widgets. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.14 Lua binding `ui.so`: a standard widgets (`ui-lua.md`), b custom widgets (`ui-lua-custom.md`). | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.2.15 Double-click: a word select (`ui-double-click.md`), b title bar maximize (`wm-title-double-click.md`). | ✅ |  | a: S, b: S |
| &nbsp;&nbsp;&nbsp;9.2.16 Lua `ui.watch` for fds and sockets (`ui-lua-watch.md`). | ✅ |  | S |
| &nbsp;&nbsp;&nbsp;9.2.17 Tree view: a store (`tree-store.md`), b widget (`tree-view.md`), c lines and icons (`tree-lines.md`). | ✅ | | a: M, b: L, c: S |
| &nbsp;&nbsp;&nbsp;9.2.18 Markdown view: a model (`md-doc.md`), b layout (`md-layout.md`), c widget (`md-view.md`). | ✅ |  | a: M, b: L, c: M |
| &nbsp;&nbsp;&nbsp;9.2.18d Markdown view: text selection and copy. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19 Code editor widget, in three parts. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19a Code editor: editing, line numbers, undo. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19b Code editor: syntax highlighting. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19c Code editor: vi mode. |  |  |  |
| 9.3 GUI terminal (`term` program and widget). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3a Widget and `term` program. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3b Scrollback, selection, mouse reports. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3c Font and colors settings in `term`. |  |  |  |
| 9.4 Useful apps. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4a Wi-Fi config app. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.4b Calendar from the clock icon (`wm-calendar.md`). | ✅ |  | M |
| &nbsp;&nbsp;&nbsp;9.4c Calculator, Standard and Programmer: a engine (`calc-engine.md`), b UI (`calc-ui.md`). | ✅ |  | a: M, b: M |
| &nbsp;&nbsp;&nbsp;9.4d Notepad: a text area with open and save. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4e Simple games: Solitaire, Flappy Bird. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4f Settings app: a appearance (`settings-appearance.md`), b system (`settings-system.md`), c input. | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.4g Decide the Settings app's memory overview (PLAN session). |  |  |  |
| 9.5 Programming IDE, Lua first, C later. |  |  |  |
| 9.6 Boot into the GUI by default. | ✅ | ✅ |  |
| 9.7 Desktop settings: background color and image. |  |  |  |
| 9.8 Text editor app on the code editor widget. |  |  |  |
| 9.9 File manager built on the tree view. |  |  |  |
| 9.10 Pixel art editor (FVB images). |  |  |  |
| 9.11 Markdown viewer app. |  |  |  |
| 9.12 Help navigator over Markdown pages. |  |  |  |
| 9.13 Virtual desktops in the WM. |  |  |  |

### 10. I2C API (anytime after 2)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 10.1 Shared, locked I2C bus for programs. |  | ✅ |  |
| 10.2 Maybe: GPIO, I2C and SPI on an expansion header. |  |  |  |

### 11. Audio (when the kit arrives)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 11.1 Wire the I2S audio kit. |  |  |  |
| 11.2 I2S driver, speaker on/off. |  |  |  |
| 11.3 Audio API for programs (a device fd if 2.3 exists). |  |  |  |
| 11.4 `play file.wav`; then a small synth/tracker demo. |  |  |  |

### 12. Project webpage

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 12.1 Project webpage: a placeholder now, the real page after 9.3. |  |  |  |
| 12.2 User and programmer documentation in Markdown. |  |  |  |

### 14. Far future

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 14.1 GUI polish: proportional fonts. |  |  |  |
| 14.2 C compiler (+ the rest of binutils). |  |  |  |
| 14.3 Simple browser → needs 8.5, 9. |  |  |  |
| 14.4 Emulator on the PC. |  |  |  |
| 14.5 Parallel or QSPI link to the graphics card. |  |  |  |
| 14.6 Port DOOM. |  |  |  |
| 14.7 Firmware update from SD or network. |  |  |  |
| 14.8 Games and demos showing graphics + audio. |  |  |  |
| 14.9 Shared libraries for programs. |  |  |  |

## Track B: hardware (Andre)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| B1 Freeze the pin budget. |  |  |  |
| B2 Schematic → needs B1. |  |  |  |

