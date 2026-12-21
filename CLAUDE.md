# Ace of Clubs

A homebrew computer, the first of a series named after playing cards (Ace of Clubs, then other cards): a custom OS on FreeRTOS for an ESP32-S3 (N16R8), with a separate Pico 2 graphics card over SPI. Programs are standard C, compiled to ELF and loaded from the SD card or the built-in ROM disk.

## How we work

@.claude/WORKING_AGREEMENT.md

Project-specific notes on the agreement:
- Claude's documents live in `.claude/`; `TASKS.md` (the roadmap, shared with Andre) is at the repo root; `doc/` is the human documentation.
- Plans and tasks: when a plan is finished for a task in `TASKS.md`, annotate that task with the name of the plan file (`.claude/plans/<topic>.md`). A DEVELOP session deletes the plan file when the task is developed (git history keeps it) and moves the task's row to `.claude/TASKS_DONE.md` in the same commit.
- Branching: commit and push straight to `master` for now. We'll move to branch/PR per feature later.
- Sessions follow the tracks; start one with `/planning`, `/dev`, `/devplan`, `/test` or `/doc` (each skill holds its track's rules).

## Documentation map

- `TASKS.md` (repo root): the roadmap. Part 1 holds the open tasks, one table per numbered section (Task, Planned, Effort); `.claude/TASKS_DONE.md` the done tasks, by section. Read the current milestone's section when picking work. Never renumber tasks.
- `.claude/STATUS.md`: what's done and what's next. Read it at session start.
- `.claude/TASK_NOTES.md`: the long original texts of shortened TASKS.md rows, by task number. Grep it; don't read it whole.
- Decisions: settled ones, each an entry (what and why) with a bold title. A module's decisions are in the `## Decisions` section of its module file; cross-cutting ones (workflow, repository, build, hardware-wide) in `.claude/DECISIONS.md`; superseded ones in `.claude/DECISIONS_ARCHIVE.md` (not read). A reference like DECISIONS "Settings app (9.4f)" names an entry by title: grep `.claude/` for it. Check before reopening a topic.
- `.claude/design.md`: overall design and the **module index**.
- `.claude/modules/kernel/*.md`, `.claude/modules/apps/*.md`: one file per module, with its details, Code map, decisions and open design questions.
- `.claude/OPEN_QUESTIONS.md`: provisional choices made in code/tests.
- `.claude/COVERAGE.md`: what the board test battery (`test/board/`) checks, file by file, what it leaves out, and the checks Andre does by hand.
- `.claude/FAILURE.md`: the last full battery run (written by TEST).
- `doc/`: the user documentation (user, developer and internals; landing page `doc/README.md` lists every page), read in the Help app and on GitHub. It is the single source of truth for **what the system does**: programs and their options, every SDK header and function (behavior, errors, limits), the kernel's headers, boot, memory, processes, file systems, IPC, networking, hardware and pinout, the build. `.claude/` holds only what `doc/` does not: why (decisions), how the code is laid out (Code maps), plans, status, open questions and test coverage; it points to `doc/` instead of repeating it. It follows `.claude/DOCUMENTATION.md` (read it before writing a page) and is kept in sync. DEVELOP writes it with the code: a code change updates the pages it affects in the same commit; new pages are roadmap tasks. PLAN may also edit it for facts settled outside the code (hardware, wiring).

To save tokens: at session start read only `.claude/STATUS.md`. Don't read `.claude/DECISIONS.md` or `.claude/OPEN_QUESTIONS.md` whole; grep `.claude/` for the topic at hand. Keep build and serial output short (`make` is quiet by default; `make V=1` only when the full log is needed). Read only the module files relevant to the current task, not the whole `.claude/modules/` tree. For how something behaves today (a program, a header, an error, a limit), read its `doc/` page first: find it in `doc/README.md`'s tree or with `grep -rl <name> doc/`. When a module's design changes, update its file. Update `design.md` only if the overall picture or the module list changes.

## Status

Firmware lives in `kernel/`: ESP-IDF v6.1.1 project for the ESP32-S3 N16R8, driven by a Makefile wrapper (`source load-esp32.sh`, then `make`, both in `kernel/`). The firmware is a single ESP-IDF component (`kernel/main/CMakeLists.txt` lists every module folder). Public module interfaces are headers directly in `kernel/` and `kernel/drivers/` (included as `"fs.h"`, `"drivers/tty.h"`); each module's sources and private headers live in `kernel/<module>/` or `kernel/drivers/<driver>/`; `make test` runs host unit tests. The programs built into `/sys` live in `programs/sh/` (text programs, `/sys/sh`) and `programs/wm/` (window programs, `/sys/wm`), one folder per program (`sbase/` and `sbase-port/` are the sbase tools, built by `kernel/main/rom.cmake`). The program SDK is `sdk/`; the board test battery is `test/board/`. See `.claude/STATUS.md` for progress. Ask before adding any new tool or dependency.
