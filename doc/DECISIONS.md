# Decisions

- **2026-12-03, Design docs split per module.** `doc/design.md` keeps the overview and module index; each kernel component and app has its own file under `doc/modules/{kernel,apps}/`. Why: so a session loads only the modules it works on.
- **2026-12-03, `doc/` folder.** Kept `doc/` instead of the agreement's `docs/`. Why: avoid churn; CLAUDE.md notes the mapping.
- **2026-12-03, Branching.** Commit and push straight to `master` for now. Why: early, solo project; move to branch/PR per feature later.
- **2026-12-03, Working agreement loading.** CLAUDE.md imports `@doc/WORKING_AGREEMENT.md`. Why: keeps the agreement versioned with the project and always in context.
- **2026-12-03, Toolchain.** ESP-IDF v6.1.1 (CMake/Ninja via `idf.py`), wrapped by the bench Makefile in `src/`. Why: official SDK; the template was already in use on the bench.
- **2026-12-03, ESP-IDF components.** One `main` component for now, with every ESP-IDF component the hardware needs (SD/FAT, SPI, I2S, I2C, UART, GPIO, Wi-Fi/lwIP, PSRAM) in its PRIV_REQUIRES. Per-module component directories come later. Why: the build is ready for kernel work without choosing the directory layout yet.
- **2026-12-03, Target config.** esp32s3, 16 MB flash, 8 MB octal PSRAM in the malloc heap. Why: matches the N16R8 DevKit.
- **2026-12-03, Serial ports.** UART0 (DevKit "UART" port, through the USB-serial bridge) is the computer's serial terminal (kshell). the firmware writes it directly with the UART driver (`uart_write_bytes`), not through stdio. The ESP-IDF console (`printf`, boot and `ESP_LOGx` logs, panics) goes to native USB-Serial-JTAG (the "USB" port), which is also used for flashing. Why: debug output never mixes with the terminal. Caveat: the boot ROM still prints a few lines on UART0 at reset; the firmware clears the screen (ANSI) after boot. Silencing the ROM needs a permanent eFuse, so not done.
