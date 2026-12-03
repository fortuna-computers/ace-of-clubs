# Fortuna 7

A homebrew computer: a custom OS on FreeRTOS for an ESP32-S3 (N16R8), with a separate Pico 2 graphics card over SPI. Programs are standard C, compiled to ELF and loaded from the SD card.

## How we work

@doc/WORKING_AGREEMENT.md

Project-specific notes on the agreement:
- The agreement says `docs/`; in this repo that folder is `doc/` (`doc/STATUS.md`, `doc/DECISIONS.md`, `doc/OPEN_QUESTIONS.md`).
- Branching: commit and push straight to `master` for now. We'll move to branch/PR per feature later.

## Documentation map

- `doc/STATUS.md`: what's done and what's next. Read it at session start.
- `doc/DECISIONS.md`: settled decisions. Check it before reopening a topic.
- `doc/design.md`: overall design and the **module index**.
- `doc/modules/kernel/*.md`, `doc/modules/apps/*.md`: one file per module, with its details and open design questions.
- `doc/OPEN_QUESTIONS.md`: provisional choices made in code/tests (create it when the first one comes up).

To save context, read only the module files relevant to the current task, not the whole `doc/modules/` tree. When a module's design changes, update its file. Update `design.md` only if the overall picture or the module list changes.

## Status

Firmware lives in `src/`: ESP-IDF v6.1.1 project for the ESP32-S3 N16R8, driven by a Makefile wrapper (`source src/load-esp32.sh`, then `make` in `src/`). It only prints "Hello World!" so far. Ask before adding any new tool or dependency.
