# Ace of Clubs

A homebrew computer, the first of a series named after playing cards (Ace of Clubs, then other cards): a custom OS on FreeRTOS for an ESP32-S3 (N16R8), with a separate Pico 2 graphics card over SPI. Programs are standard C, compiled to ELF and loaded from the SD card or the built-in ROM disk.

## How we work

@doc/WORKING_AGREEMENT.md

Project-specific notes on the agreement:
- The agreement says `docs/`; in this repo that folder is `doc/` (`doc/STATUS.md`, `doc/DECISIONS.md`, `doc/OPEN_QUESTIONS.md`).
- Branching: commit and push straight to `master` for now. We'll move to branch/PR per feature later.

## Documentation map

- `doc/STATUS.md`: what's done and what's next. Read it at session start.
- `doc/TASKS.md`: the roadmap (numbered milestones and dependencies). Read the current milestone's section when picking work. Each task has a checkbox; never renumber or remove tasks.
- `doc/DONE.md`: roadmap sections whose tasks are all done, moved from TASKS.md whole.
- `doc/DECISIONS.md`: settled decisions. Check it before reopening a topic.
- `doc/design.md`: overall design and the **module index**.
- `doc/modules/kernel/*.md`, `doc/modules/apps/*.md`: one file per module, with its details and open design questions.
- `doc/OPEN_QUESTIONS.md`: provisional choices made in code/tests.
- `manual/FEATURES.md`: every implemented feature, by layer. Living document (not a snapshot). Keep it up to date: update it in the same commit whenever a feature lands, changes or is removed.
- `manual/kernel-api.md`: every public kernel interface (headers in `src/kernel/` and `src/kernel/drivers/`), function by function. Keep it up to date: update it in the same commit whenever a public kernel header changes.
- `manual/programming.md` and `manual/kernel.md`: system documentation (program API; kernel internals). Snapshots: update them **only when asked**, not with other changes.

To save tokens: at session start read only `doc/STATUS.md`. Don't read `doc/DECISIONS.md` or `doc/OPEN_QUESTIONS.md` whole; grep them for the topic at hand. Keep build and serial output short (`make` is quiet by default; `make V=1` only when the full log is needed). Read only the module files relevant to the current task, not the whole `doc/modules/` tree. When a module's design changes, update its file. Update `design.md` only if the overall picture or the module list changes.

## Status

Firmware lives in `src/`: ESP-IDF v6.1.1 project for the ESP32-S3 N16R8, driven by a Makefile wrapper (`source src/load-esp32.sh`, then `make` in `src/`). The firmware is a single ESP-IDF component (`src/main/CMakeLists.txt` lists every module folder). Public module interfaces are headers directly in `src/kernel/` and `src/kernel/drivers/` (included as `"fs.h"`, `"drivers/tty.h"`); each module's sources and private headers live in `src/kernel/<module>/` or `src/kernel/drivers/<driver>/`; `make test` runs host unit tests. See `doc/STATUS.md` for progress. Ask before adding any new tool or dependency.
