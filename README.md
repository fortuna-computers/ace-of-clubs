# Ace of Clubs
A homemade computer based on an ESP32-S3: the first of a series, each named after a card of the deck.

## What's where

| Folder | What |
|--------|------|
| `kernel/` | The OS: an ESP-IDF project for the ESP32-S3 (FreeRTOS underneath). Build, flash and test from here with `make` (see `kernel/README.md`). |
| `programs/` | The programs built into the ROM disk (`/rom`): `init`, the shell `sh`, `vi`, Lua, the test programs, and the sbase Unix tools with their port. |
| `sdk/` | The program SDK: headers and make/CMake recipes to build programs and Lua C modules outside the firmware tree. |
| `test/board/` | The board test battery: drives the real board over its serial terminal (`make board-test`). |
| `doc/` | Human documentation: feature list, kernel API, programming guide, kernel internals. |
| `schematic/` | The main board's KiCad schematic (`schematic.pdf` is its printout). |
| `.claude/` | Working notes for Claude Code: status, roadmap, decisions, design and module notes. |
