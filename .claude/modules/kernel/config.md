# Config

Part of the kernel. See [design.md](../../design.md) for the overview. Task 7.1 (DECISIONS 2026-12-06, "Config storage").

Settings as `section.key = value` in two INI layers, `/sys/etc/system.conf` (built in, `programs/etc/system.conf`) under `/sd/etc/system.conf` (the user's), merged per key. What the user and programs see (format, keys, `config`, `ace_config_*`, Lua) is in `doc/user/configuration.md`, `doc/user/apps/shell/config.md`, `doc/developer/ace/ace-config.md`; the kernel header in `doc/internals/modules/kernel-config.md`.

## Format

Beyond `doc/`: `;` also starts a comment line; a line over 320 bytes is bad; bad lines are logged on every read as `W config: /sd/etc/system.conf:4: no '=' (key = value); line skipped`; a key given twice: the last counts.

## Implementation (`kernel/config/`)

- `config_parse.c`: the format on text in memory (parse with callbacks, the merged list, the edit of a file's text). Plain C with its own types (host tests can't include `esp_err.h`); `config.c` static-asserts the limits match. Host tests in `test/`.
- `config.c`: every call reads both files whole (at most 16 KB each, raw `open`/`read` through the VFS) and merges them; no cache, so hand edits apply at once. One `_lock_t` (newlib's, set up on first use) around reads and writes.
- **Writing** keeps the SD file's other lines as they are, comments and bad lines included: a set replaces the key's first line (later duplicates are dropped), else goes after the last setting of the section's last header, else into a new section at the end. A missing last `\n` is added. Creates `/sd/etc`. Writes `system.conf.new`, then unlink and rename (FatFs's rename won't replace). Writing the same value again leaves the file untouched.
- The debug console logs `config: set section.key`, never the value (it may be a secret).

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-06, Config storage (task 7.1).** Settings are one INI file (`[section]`, `key = value`) in two layers: `/sys/etc/system.conf`, read-only defaults built into the firmware like the programs, and `/sd/etc/system.conf`, the user's; a key on the SD card counts instead of the built-in one (merge per key). No NVS, no new partition. A kernel module `config` exported as `<ace/config.h>`: `ace_config_has`, `ace_config_get(section, key, dflt, buf, size)`, `ace_config_set`, `ace_config_unset`, `ace_config_entry(i, &e)`; front-ends: a `config` command and Lua `ace.config_*`. Nothing applies a setting yet. Why: user-editable text files with one format for every program, that work with built-in defaults when there is no card. Andre's choices.

## Open questions

See OPEN_QUESTIONS ("Config"). Not done: nothing applies a setting yet (time zone, boot-to-GUI come with their tasks).
