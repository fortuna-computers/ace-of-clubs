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
| 16.1 Faster development tasks. | ✅ | ✅ |  |
| 16.2 Bug. |  | ✅ |  |

### 1. Housekeeping

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 1.5 Possible. |  |  |  |
| 1.6 exFAT. |  |  |  |
| 1.7 Program folders. |  |  |  |

### 3. Shell → needs 2

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 3.5 binutils, small. |  |  |  |
| 3.10 MOTD and a `help` command for the shell. |  |  |  |
| 3.11 Terminal scrollback. |  |  |  |
| 3.12 Mouse support in the terminal. |  |  |  |

### 3.6 kshell back to a monitor

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 3.6 Move kshell's file commands to coreutils; kshell goes back to being a monitor. |  |  |  |

### 5. Lua C modules → needs 4

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 5.2 Later: Lua bindings for gpu, audio, i2c (→ needs 9.0, 10, 11). |  |  |  |

### 6. Processes, part 2 → needs 2

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 6.4 `poll()` on pipes, the TTY, message queues and sockets. |  | ✅ |  |

### 15. Terminal emulation → needed by 8.12, 9.3

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 15.1 libvterm: port it (`sdk/vterm/`, release 0.3.3, `ACE_VTERM`). See `modules/apps/vterm.md`. | ✅ | ✅ |  |
| 15.2 A test program that feeds escape sequences through libvterm and dumps the screen. | ✅ | ✅ |  |
| 15.3 Pseudo-terminals. | ✅ | ✅ |  |

### 8. Networking → needs 2.3 (fds), 6.4 (`poll`), 7 (config)
Listed in working order (reorganized 2026-12-06, DECISIONS); numbers stay as first given.

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| **Step 1, getting online** | | |  |
| 8.1 Wi-Fi in the kernel. |  | ✅ |  |
| 8.8 Sockets for programs. | ✅ | ✅ |  |
| 8.2 `wifi` command. | ✅ | ✅ |  |
| 8.14 `ping`. | ✅ | ✅ |  |
| 8.13 Lua `socket` module: LuaSocket ported (DECISIONS 2026-12-06) → needs 8.8. | ✅ | ✅ |  |
| **Step 2** | | |  |
| 8.4 netutils, our own. | ✅ | ✅ |  |
| **Step 3** | | |  |
| 8.3 NTP (ESP-IDF's `esp_sntp`) to correct the DS1307's drift. | ✅ | ✅ |  |
| **Step 4** | | |  |
| 8.9 `telnet` client (our own; DECISIONS 2026-12-06 "telnet client (8.9)"). | ✅ | ✅ |  |
| **Step 5** | | |  |
| 8.5 curl-like `fetch`, plain HTTP. | ✅ | ✅ |  |
| 8.10 gopher client (our own, full-screen; DECISIONS 2026-12-06 "gopher client (8.10)"). | ✅ | ✅ |  |
| **Step 6, encryption** | | |  |
| 8.11 TLS for programs (mbedTLS, part of ESP-IDF, through the SDK); HTTPS in `fetch`. | ✅ | ✅ |  |
| 8.17 Lua `ssl` module. | ✅ | ✅ |  |
| 8.12 SSH client on Monocypher, modern subset only. Plan: `ssh-crypto.md`, `ssh-proto.md`, `ssh-client.md`. | ✅ |  | a: M, b: L, c: M |
| **Maybe, later** | | |  |
| 8.6 Remote access. |  |  |  |
| 8.7 SSH server. |  |  |  |
| 8.15 Name resolution in detail. |  |  |  |
| 8.16 `traceroute`. |  |  |  |

### 9. GUI → needs 9.0

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 9.0 Prerequisites: |  |  |  |
| &nbsp;&nbsp;&nbsp;9.0.1 Graphics card protocol module on top of `gpu`. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.2 Keyboard/mouse input reaching the ESP32 as events. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.0.3 Client ↔ window-manager IPC, on top of 6.3's mechanism. | ✅ | ✅ |  |
| 9.1 Window manager. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.1.1 Menu bar at the top with the focused window's menus, frames restyled, theme in `[wm]` keys. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.2 The bar's own parts. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.1.3 Window management. | ✅ | ✅ |  |
| 9.2 Widget library. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.1 Core. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.2 Label. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.3 Button. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.4 Check box and radio button. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.5 Text field. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.6 Scrollbar. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.7 List box. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.8 Drop-down. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.9 Popup (context) menu (done 2026-12-07; `doc/wm.md` "Popup menus", `sdk/ui/ui_context.c`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.10 Group box, image, progress bar. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.11 Text area. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.12 Dialogs. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.13 Clipboard in the WM, `ui_clip_*`, copy/cut/paste in text widgets. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.2.14 Lua binding. Plan: `ui-lua.md`, `ui-lua-custom.md`. | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.2.15 Double-click. Plan: `ui-double-click.md`, `wm-title-double-click.md`. | ✅ |  | a: S, b: S |
| &nbsp;&nbsp;&nbsp;9.2.16 Lua fd watches. Plan: `ui-lua-watch.md`. | ✅ |  | S |
| &nbsp;&nbsp;&nbsp;9.2.17 Tree view with lazy children, icons and dotted lines. Plan: `tree-store.md`, `tree-view.md`, `tree-lines.md`. | ✅ | | a: M, b: L, c: S |
| &nbsp;&nbsp;&nbsp;9.2.18 Markdown view widget, for the viewer. Plan: `md-doc.md`, `md-layout.md`, `md-view.md`. | ✅ |  | a: M, b: L, c: M |
| &nbsp;&nbsp;&nbsp;9.2.18d Markdown view. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19 Code editor widget. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19a Code editor. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19b Code editor. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.2.19c Code editor. |  |  |  |
| 9.3 GUI terminal. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3a Widget and `term`. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3b Scrollback, selection with copy-on-select, mouse reports. | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.3c Terminal settings in `term` itself. |  |  |  |
| 9.4 Useful apps, in subtasks (2026-12-08; the file manager is its own task, 9.9). |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4a Wi-Fi config app `/sys/wificonf` (done; `modules/apps/wificonf.md`). | ✅ | ✅ |  |
| &nbsp;&nbsp;&nbsp;9.4b Calendar, started from the clock icon. Plan: `wm-calendar.md`. | ✅ |  | M |
| &nbsp;&nbsp;&nbsp;9.4c Calculator. Plan: `calc-engine.md`, `calc-ui.md`. | ✅ |  | a: M, b: M |
| &nbsp;&nbsp;&nbsp;9.4d Notepad. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4e Simple games, first Solitaire, then Flappy Bird. |  |  |  |
| &nbsp;&nbsp;&nbsp;9.4f Settings app `/sys/settings`. Plan: `settings-appearance.md`, `settings-system.md`. | ✅ |  | a: L, b: M |
| &nbsp;&nbsp;&nbsp;9.4g Decide the Settings app's memory overview. |  |  |  |
| 9.5 Programming IDE (from the 3.4 editor; Lua first, C later). |  |  |  |
| 9.6 Boot into the GUI by default; a physical button enters kshell. | ✅ | ✅ |  |
| 9.7 Desktop management. |  |  |  |
| 9.8 Multi-line editor widget. |  |  |  |
| 9.9 File manager. |  |  |  |
| 9.10 Pixel art editor. |  |  |  |
| 9.11 Markdown viewer app. |  |  |  |
| 9.12 Help navigator. |  |  |  |
| 9.13 Multiple virtual displays (virtual desktops) in the WM. Needs 9.1.3. |  |  |  |

### 10. I2C API (anytime after 2)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 10.1 The DS1307 already shares the bus. |  | ✅ |  |
| 10.2 Maybe broader "external I/O": GPIO + I2C (+ SPI?) on an expansion header. |  |  |  |

### 11. Audio (when the kit arrives)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 11.1 Wire the Lonely Binary I2S kit. |  |  |  |
| 11.2 I2S driver, speaker on/off. |  |  |  |
| 11.3 Audio API for programs (a device fd if 2.3 exists). |  |  |  |
| 11.4 `play file.wav`; then a small synth/tracker demo. |  |  |  |

### 12. Project webpage

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 12.1 A placeholder anytime; the real page after 9.3, when there are screenshots. |  |  |  |
| 12.2 Full user and programmer documentation. |  |  |  |

### 14. Far future

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| 14.1 GUI polish: proportional fonts. |  |  |  |
| 14.2 C compiler (+ the rest of binutils). |  |  |  |
| 14.3 Simple browser → needs 8.5, 9. |  |  |  |
| 14.4 Ace of Clubs emulator on the PC. |  |  |  |
| 14.5 Parallel. |  |  |  |
| 14.6 Port DOOM. |  |  |  |
| 14.7 Firmware update from the SD card or the network (needs two app partitions). |  |  |  |
| 14.8 Games and demos showing graphics + audio. |  |  |  |
| 14.9 Shared libraries for programs (`loader.md`, open questions). |  |  |  |

## Track B: hardware (Andre)

| Task | Planned | Implemented | Effort |
|---|:-:|:-:|:-:|
| B1 Freeze the pin budget. |  |  |  |
| B2 Schematic → needs B1. |  |  |  |

