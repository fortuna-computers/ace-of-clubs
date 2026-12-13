# Ace of Clubs

A homebrew computer, the first of a series named after playing cards (Ace of Clubs, then other cards): a custom OS on FreeRTOS for an ESP32-S3 (N16R8), with a separate Pico 2 graphics card over SPI. Programs are standard C, compiled to ELF and loaded from the SD card or the built-in ROM disk.

## How we work

@.claude/WORKING_AGREEMENT.md

Project-specific notes on the agreement:
- The agreement says `docs/`; in this repo Claude's documents live in `.claude/` (`.claude/STATUS.md`, `.claude/DECISIONS.md`, `.claude/OPEN_QUESTIONS.md`, plans in `.claude/plans/`). `doc/` is the human documentation.
- Plans and tasks: when a plan is finished for a task in `.claude/TASKS.md`, annotate that task with the name of the plan file (`.claude/plans/<topic>.md`). When the plan is developed and its file deleted, update the annotation accordingly.
- Branching: commit and push straight to `master` for now. We'll move to branch/PR per feature later.
- Board tests: DEVELOP sessions run only the battery files the change touches (`BOARD_TEST_ARGS="poll ipc" make board-test`; names are the `test/board/*.t` files) plus host `make test`. The full battery (~4 min) is run by the TEST session, which reports in `.claude/FAILURE.md`.
- Ending a task: DEVELOP commits and pushes the code, with `Decisions:` and `Open questions:` sections in the commit message body listing what was settled or left open (the conversation is gone after `/clear`, so the commit carries them), then deletes `DEV.lock`. `TEST.lock` is not a hand-off: it guards the board and is held only while flashing or running board tests. The `.claude/` docs, including the STATUS handoff, are then updated by `/wrapup` in a DOCUMENTATION session, as a separate `Docs:` commit.
- Sessions follow the tracks in `.claude/agreements/`; start one with `/planning`, `/dev`, `/test` or `/doc`.

## Documentation map

- `.claude/STATUS.md`: what's done and what's next. Read it at session start.
- `.claude/TASKS.md`: the roadmap (numbered milestones and dependencies). Read the current milestone's section when picking work. Each section is a table (Task, Planned, Implemented); never renumber or remove tasks.
- `.claude/TASK_NOTES.md`: the long original texts of shortened TASKS.md rows, by task number. Grep it; don't read it whole.
- `.claude/TASKS.md`, Part 2: the done tasks, by section. (`.claude/DONE.md` is only a pointer.)
- `.claude/DECISIONS.md`: settled decisions. Check it before reopening a topic.
- `.claude/design.md`: overall design and the **module index**.
- `.claude/modules/kernel/*.md`, `.claude/modules/apps/*.md`: one file per module, with its details and open design questions.
- `.claude/OPEN_QUESTIONS.md`: provisional choices made in code/tests.
- `.claude/COVERAGE.md`: what the board test battery (`test/board/`) checks, file by file, and what it leaves out.
- `doc/`: human documentation (`FEATURES.md`, `kernel-api.md`, `programming.md`, `kernel.md`). Not kept up to date for now: update it **only when asked**, not with other changes.

To save tokens: at session start read only `.claude/STATUS.md`. Don't read `.claude/DECISIONS.md` or `.claude/OPEN_QUESTIONS.md` whole; grep them for the topic at hand. Keep build and serial output short (`make` is quiet by default; `make V=1` only when the full log is needed). Read only the module files relevant to the current task, not the whole `.claude/modules/` tree. When a module's design changes, update its file. Update `design.md` only if the overall picture or the module list changes.

## Status

Firmware lives in `kernel/`: ESP-IDF v6.1.1 project for the ESP32-S3 N16R8, driven by a Makefile wrapper (`source load-esp32.sh`, then `make`, both in `kernel/`). The firmware is a single ESP-IDF component (`kernel/main/CMakeLists.txt` lists every module folder). Public module interfaces are headers directly in `kernel/` and `kernel/drivers/` (included as `"fs.h"`, `"drivers/tty.h"`); each module's sources and private headers live in `kernel/<module>/` or `kernel/drivers/<driver>/`; `make test` runs host unit tests. The programs built into `/sys` live in `programs/` (one folder per program; `sbase/` and `sbase-port/` are the sbase tools, built by `kernel/main/rom.cmake`). The program SDK is `sdk/`; the board test battery is `test/board/`. See `.claude/STATUS.md` for progress. Ask before adding any new tool or dependency.
