# Plan: speaker switch for programs (11.8a)

One DEVELOP session, one commit. Needs 11.3d (plan [`audio-volume.md`](audio-volume.md):
`ace_audio_volume`, the `volume` program, `kernel/audio/volume.c` and its
`audio_save` task). Read `kernel/audio.h`, `kernel/audio/volume.c`,
`kernel/proc/proc_ace_audio.c`, `programs/sh/volume/volume.c` and
`sdk/include/ace/audio.h` first; if any is missing, stop.

## Goal

Programs read and switch the speaker (the NS4168 amp's CTRL on GPIO 2, via
the driver's `i2s_out_speaker()`), the choice survives a reboot, and
`volume speaker [on|off]` does it from the shell. The headphones (PCM5102)
are not affected: they always play. 11.8b's bar button uses these calls.

## Decisions

- `.claude/modules/kernel/audio.md`, "Volume button (11.8) planned" (calls,
  errors, file, command); "Master volume (11.3d)" for the save task.
- What the code needs beyond the entry:
  ```c
  // kernel/audio.h (added)
  #define AUDIO_SPEAKER_FILE "/sd/var/speaker"
  // Switches the speaker (the amp) on or off; the headphones always play.
  // Saved to AUDIO_SPEAKER_FILE about 1 s after the last change.
  // ESP_ERR_INVALID_STATE: audio_init did not succeed.
  esp_err_t audio_set_speaker(bool on);
  // 1 on, 0 off, -1 when audio_init did not succeed.
  int audio_get_speaker(void);

  // sdk/include/ace/audio.h (added)
  // 1 when the speaker plays, 0 when it is off (the headphones always
  // play). ENODEV: no audio.
  int ace_audio_speaker(void);
  // Switches the speaker: on 1, off 0; saved on the SD card about a second
  // later. EINVAL: on is not 0 or 1. ENODEV: no audio.
  int ace_audio_set_speaker(int on);
  ```
  `sdk/symbols.txt`, `# <ace/audio.h>` block: `ace_audio_speaker
  proc_ace_audio_speaker`, `ace_audio_set_speaker proc_ace_audio_set_speaker`.
- File: one line, `on` or `off` (a trailing newline allowed). Missing,
  unreadable or anything else → on (log a warning for "anything else"). No SD
  → works unsaved, like the volume.
- Boot: `audio_init` reads the file after the volume and calls
  `i2s_out_speaker()` with it (the driver turns the speaker on at its own
  init; a brief "on" before `audio_init` is fine).

## Steps

1. `kernel/audio/volume.c`: add `speaker_load()` / `speaker_save()` next to
   the volume's, and make the `audio_save` task save both: after its quiet
   second it writes the volume if it differs from the last saved value and
   the speaker if it differs from its last saved value (separate `last_saved`
   for each, both seeded at boot). Same `saves` / `save_errors` counters and
   the same warning wording (`speaker not saved to %s: %s`). If the file
   name `volume.c` no longer fits, keep it (note in the Code map: "volume
   and speaker files").
2. `kernel/audio/mixer.c` (or wherever `audio_set_volume` lives):
   `audio_set_speaker` (INVALID_STATE before init; calls
   `i2s_out_speaker(on)`, then notifies the save task) and
   `audio_get_speaker` (`i2s_out_speaker_on()`, -1 before init). Comments
   in `kernel/audio.h` as above.
3. kshell (`kernel/kshell/kshell_audio.c`): `audio speaker on|off` already
   exists (11.2b); make it call `audio_set_speaker` so it is saved too
   (written ~1 s after leaving kshell).
4. `kernel/proc/proc_ace_audio.c`: `proc_ace_audio_speaker` (-1 → `ENODEV`)
   and `proc_ace_audio_set_speaker` (`on` not 0/1 → `EINVAL` before calling
   the kernel; `ESP_ERR_INVALID_STATE` → `ENODEV`). Symbols and SDK header.
5. `programs/sh/volume/volume.c`: a first argument `speaker`:
   - `volume speaker`: prints `on` or `off`;
   - `volume speaker on|off`: sets it, prints nothing;
   - anything else after `speaker`, or a third argument: usage, exit 2.
   Usage line becomes `usage: volume [N|+N|-N|speaker [on|off]]` (update
   11.3d's test lines that print it). A failed call: `volume: <strerror>`,
   exit 1.
6. Tests:
   - Board, `test/board/audio.t`, appended:
     ```
     $ volume speaker
     on
     $ volume speaker off
     $ volume speaker
     off
     $ sleep 2
     $ cat /sd/var/speaker
     off
     $ volume speaker on
     $ volume speaker
     on
     $! volume speaker maybe
     usage: volume [N|+N|-N|speaker [on|off]]
     ? 2
     $! volume speaker on x
     usage: volume [N|+N|-N|speaker [on|off]]
     ? 2
     ```
     (Same `$!`/`? N` note as 11.3d's plan; the battery must leave the
     speaker on.)
   - `programs/tests/` has an audio test program from 11.3a/b (`synthtest`
     or similar): add two checks there if it already tests `ace_audio_*`:
     `ace_audio_set_speaker(2)` → -1/`EINVAL`, and set 0 then read 0, set 1
     then read 1. Otherwise only the `.t` lines.
   - Run `make test`, `make board-test BOARD_TEST_ARGS="audio.t"`, then the
     full battery once.
   - `.claude/COVERAGE.md`: the new checks; "Checks by hand": `volume speaker
     off` silences the speaker but not the headphones during `beep`; it
     stays off after a reboot (wait 2 s first).
7. Docs (same commit):
   - `doc/developer/ace/ace-audio.md`: the two calls.
   - `doc/user/apps/shell/volume.md`: the `speaker` form.
   - `doc/internals/modules/kernel-audio.md`: the speaker file, the save task
     now saving both.
   - The page listing `/sd`'s layout: `/sd/var/speaker`.
   - `doc/user/kshell.md`: `audio speaker` is saved.
   - `.claude/modules/kernel/audio.md` Code map line for `volume.c`.
8. Commit (`git add -A`, "Audio: 11.8a speaker switch for programs, volume
   speaker"), delete this plan file in the same commit, mark 11.8a done in
   `TASKS.md` (11.8 moves to Part 2 only with 11.8b). Push.

## Open

- A reboot within 1 s of a switch loses it (like the volume, OPEN_QUESTIONS
  "Volume save delay").
