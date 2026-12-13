# Config

Part of the kernel. See [design.md](../../design.md) for the overview. Task 7.1 (DECISIONS 2026-12-06, "Config storage").

The system's settings (time zone, boot-to-GUI, whatever later tasks need) as `section.key = value`, in one INI file with two layers:

- `/sys/etc/system.conf`: built-in defaults, part of the firmware (`programs/etc/system.conf`, in `/sys` like the programs; `etc` is in `rom.cmake`'s `rom_subdirs`). Read-only. Ships with a comment header and no keys yet.
- `/sd/etc/system.conf`: the user's own. Written by `config_set`/`config_unset`, or edited by hand.

A setting's value is the SD layer's when that has the key, else the ROM layer's (merge per key). No NVS, no new partition. Wi-Fi credentials are not here: ESP-IDF's Wi-Fi driver keeps them in NVS (DECISIONS 2026-12-06, "Wi-Fi credentials").

## Format

- `[section]` opens a section; `key = value` inside one sets a key. Names are 1–31 of `[A-Za-z0-9_-]`; values up to 255 bytes, spaces around them trimmed, no quoting, no line break.
- Lines starting (after spaces) with `#` or `;` are comments, so a value (a password) may hold `#` and `;`. Blank lines are ignored; CR LF is fine.
- Bad lines (a setting before any section, a bad name, no `=`, a value over 255 bytes, a line over 320) are skipped and logged on the debug console as `W config: /sd/etc/system.conf:4: no '=' (key = value); line skipped`. Every read logs them again.
- A key given twice: the last one counts. A missing file is an empty layer.

## Interface (`kernel/config.h`)

`config_has`, `config_get(section, key, dflt, buf, size)` (dflt when unset), `config_set`, `config_unset`, `config_entry(i, &entry)` (the merged view: ROM keys in file order with SD's value where SD has one, then the SD-only keys). `esp_err_t`; see the header for each error.

Programs reach it as `ace_config_*` in `<ace/config.h>` (`proc_ace.c` maps errors to errno: EINVAL bad name or value, ERANGE buffer too small, ENODEV no `/sd`, EFBIG the file would pass 16 KB, EIO a file could not be read), the `config` command and Lua's `ace.config_*`.

## Implementation (`kernel/config/`)

- `config_parse.c`: the format on text in memory (parse with callbacks, the merged list, the edit of a file's text). Plain C with its own types (host tests can't include `esp_err.h`); `config.c` static-asserts the limits match. Host tests in `test/`.
- `config.c`: every call reads both files whole (at most 16 KB each, raw `open`/`read` through the VFS) and merges them; no cache, so hand edits apply at once. One `_lock_t` (newlib's, set up on first use) around reads and writes.
- **Writing** keeps the SD file's other lines as they are, comments and bad lines included: a set replaces the key's first line (later duplicates are dropped), else goes after the last setting of the section's last header, else into a new section at the end. A missing last `\n` is added. Creates `/sd/etc`. Writes `system.conf.new`, then unlink and rename (FatFs's rename won't replace). Writing the same value again leaves the file untouched.
- The debug console logs `config: set section.key`, never the value (it may be a secret).

## Front-ends

- `config` (`programs/config/`): `config` lists `rom`/`sd`, `section.key = value`; `config get s.k` (exit 1 when unset), `config set s.k value` (one argument: quote spaces), `config unset s.k`. Usage errors exit 2.
- Lua (`programs/lualib/ace.so`): `config_has`, `config_get(s, k [, default])` (nil when unset and no default), `config_set`, `config_unset`, `config_entries()` → list of `{section, key, value, from_sd}`.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-06, Config storage (task 7.1).** Settings are one INI file (`[section]`, `key = value`) in two layers: `/sys/etc/system.conf`, read-only defaults built into the firmware like the programs, and `/sd/etc/system.conf`, the user's; a key on the SD card counts instead of the built-in one (merge per key). No NVS, no new partition. A kernel module `config` exported as `<ace/config.h>`: `ace_config_has`, `ace_config_get(section, key, dflt, buf, size)`, `ace_config_set`, `ace_config_unset`, `ace_config_entry(i, &e)`; front-ends: a `config` command and Lua `ace.config_*`. Nothing applies a setting yet. Why: user-editable text files with one format for every program, that work with built-in defaults when there is no card. Andre's choices.

## Open questions

See OPEN_QUESTIONS ("Config"). Not done: nothing applies a setting yet (time zone, boot-to-GUI come with their tasks).
