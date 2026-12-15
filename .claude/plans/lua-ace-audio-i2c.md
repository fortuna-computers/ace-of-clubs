# Plan: Lua bindings, part a: `ace` audio and I2C (5.2a)

Start from stash `5.2a partial (Lua audio/I2C bindings, untested)` (2026-12-15): ~230 lines in `ace.c` and `syscalls.lua` from an earlier session; check it against this plan before keeping it.

## Goal

`ace.so` gains the audio calls of `<ace/audio.h>` and the I2C calls of `<ace/i2c.h>`, so a Lua script can beep, set the volume and speaker, play synth notes, stream PCM, and talk to I2C devices.

## Decisions

Settled: `modules/apps/interpreter.md`, "Lua bindings for the rest of the system (5.2)". What the code needs beyond it:

- Conventions are `ace.c`'s own (`programs/lualib/ace.so/ace.c`): `fail(L, what)` → `nil, "what: strerror", errno` (ace.c:30); a call with nothing to return gives `true`; a wrong argument type, or an unknown option name, raises (`luaL_check*`, `luaL_checkoption`).
- Audio:
  - `ace.beep()` → `true`.
  - `ace.audio_volume()` → integer 0-100; `ace.audio_set_volume(v)` → `true` (v integer; out of 0-100 → C's `EINVAL` as `nil, msg, errno`).
  - `ace.audio_speaker()` → boolean; `ace.audio_set_speaker(on)` → `true` (`on` a boolean, `luaL_checktype` boolean; passed to C as 0/1).
  - `ace.synth_play(wave, hz, level [, env [, prio]])` → integer handle. `wave`: `"square"`, `"sine"`, `"triangle"`, `"noise"` (→ `ACE_SYNTH_SQUARE`...); `prio`: `"low"` (default) or `"high"`. `env` nil → C's `NULL`; a table `{attack=, decay=, sustain=, release=}` (ms, ms, 0-100, ms): any missing field takes the NULL envelope's value (attack 5, decay 0, sustain 100, release 50 — `doc/developer/ace/ace-audio.md` "Synthesizer"). Negative or non-integer fields raise; too-large values reach C (`EINVAL`). `hz`, `level` integers.
  - `ace.synth_set(h, hz, level)` → `true`; `ace.synth_release(h)` → `true`.
  - `ace.pcm_open(rate, bits, channels)` → integer fd (not a `posix.fd`; write with `posix.write(fd, s)`, close with `posix.close(fd)`; closed at exit, not by the GC).
- I2C:
  - `ace.i2c_transfer(addr, tx [, rxlen [, speed_hz]])` → string of `rxlen` bytes (`""` when `rxlen` is 0 or nil). `tx` a string (`""` for a pure read); `rxlen` default 0, `speed_hz` default 0 (= 100 kHz). `rxlen` above `ACE_I2C_LEN_MAX` fails with `nil, msg, EINVAL` before any call (set `errno = EINVAL`, use `fail`), as C would. Negative `rxlen` raises. Read into a stack buffer of `ACE_I2C_LEN_MAX` bytes (Lua's stack is 64 KB, `modules/apps/interpreter.md` "Stack"; 1 KB is fine).
  - `ace.i2c_scan()` → array of integers (call with a 120-entry buffer: 0x08..0x77 fits).

## Steps

1. `ace.c`: the functions above, registered in `luaopen_ace`'s table (two new groups, "audio" and "i2c", in the source order of the doc). If `ace.c` passes ~800 lines, move the audio and I2C functions to `ace_audio.c` / `ace_i2c.c` in the same folder (check how the folder's build picks up files: `kernel/main/rom.cmake`, the `<name>.so` folder rule).
2. Tests in `programs/tests/syscalls.lua` (run by `test/board/lua.t:73`):
   - Audio, skipped (one `print("skip: no audio")`) when `ace.audio_volume()` fails with ENODEV:
     - `ace.beep() == true`.
     - volume: read v, set 37, read 37, set v back; `audio_set_volume(101)` → nil, EINVAL.
     - speaker: read s, `audio_set_speaker(s)` → true; `audio_set_speaker(1)` raises (pcall false).
     - synth: `h = synth_play("square", 440, 10)` integer ≥ 16; `synth_set(h, 880, 10)` true; `synth_release(h)` true; a second `synth_release(h)` → nil, ESTALE (wait 0 ms: release already started → ESTALE per the doc); `synth_play("saw", 440, 10)` raises; `synth_play("sine", 440, 10, {attack=0, decay=50, sustain=0})` integer (ends by itself); `synth_play("sine", 10, 10)` → nil, EINVAL; `prio "high"` accepted.
     - pcm: `fd = pcm_open(8000, 8, 1)` integer; `posix.write(fd, string.rep("\128", 800))` == 800; `posix.close(fd)` true; `pcm_open(7000, 8, 1)` → nil, EINVAL.
   - I2C:
     - `ace.i2c_scan()` is a table containing 0x68 (the DS1307; see the `i2c.t:8` flake in STATUS: if this check flakes the same way, leave it and note it).
     - `ace.i2c_transfer(0x68, "\0", 1)` → nil, EACCES.
     - `ace.i2c_transfer(0x80, "\0")` → nil, EINVAL; `ace.i2c_transfer(0x50, "", 0)` → nil, EINVAL (both lengths 0); `ace.i2c_transfer(0x50, "\0", 2000)` → nil, EINVAL.
     - A free address (pick one the scan did not list, in 0x08..0x77) → nil, ENXIO.
   - errno numbers: compare with the values the doc names, through `posix`-free constants; `syscalls.lua` already compares messages or numbers somewhere: follow its style (check `msg:find("Invalid argument")` if there are no errno constants in Lua).
3. Docs:
   - `doc/developer/lua/lua-ace.md`: intro line (drop "the I2C bus" from what is left out); new sections "Audio" and "I2C" with each function, its Lua shape and a link to the C section; a short example (a falling synth note, as the C "pew").
   - `doc/developer/ace/ace-audio.md`: a `Lua: ...` line under each Synopsis; drop the "Lua has no binding for these functions yet" notes; the intro says that in Lua a failure gives `nil, message, errno`.
   - `doc/developer/ace/ace-i2c.md`: the same (drop the note under `ace_i2c_transfer`).
   - `.claude/STATUS.md` "Docs to finish": drop `ace_i2c_*` from "no Lua binding for ...".
4. `.claude/COVERAGE.md`: syscalls.lua's new checks.
5. `make` (kernel), `BOARD_TEST_ARGS="lua" make board-test`. TASKS.md: 5.2a done; delete this plan.

## Tests

As step 2. By hand (COVERAGE "Checks by hand"): `lua -e 'require("ace").synth_play("square", 440, 30, {sustain=0, decay=300})'` is heard.

## Open

- Nothing provisional.
