# Plan: master volume (11.3d)

One DEVELOP session, one commit. Needs 11.2c (the mixer, plan
[`audio-mixer.md`](audio-mixer.md)) and 11.3a (`<ace/audio.h>`, `proc_ace_audio.c`,
`test/board/audio.t`, `doc/developer/ace/ace-audio.md`, plan
[`audio-beep.md`](audio-beep.md)): read `kernel/audio.h` and `sdk/include/ace/audio.h` first;
if either is missing, stop.

## Goal

Programs read and set the master volume (`ace_audio_volume`,
`ace_audio_set_volume`), a `volume` command does it from the shell, and the
saving to `/sd/var/volume` (synchronous in 11.2c) becomes deferred: one
write after 1 s without changes, so 11.8's slider can set the volume on
every drag step.

## Decisions

- `.claude/modules/kernel/audio.md`, DECISIONS "Master volume (11.3d)" (file,
  deferred save, errors, command, what's left out); "Mixer (11.2c)" and
  "Audio API and beep (11.3a)" for the rest.
- What the code needs beyond the entries:
  ```c
  // kernel/audio.h (changed)
  // Sets the master volume (0..AUDIO_VOLUME_MAX); applies from the next
  // block and is saved to AUDIO_VOLUME_FILE about 1 s after the last change.
  // ESP_ERR_INVALID_ARG: out of range. ESP_ERR_INVALID_STATE: audio_init
  // did not succeed.
  esp_err_t audio_set_volume(int v);
  // The master volume, or -1 when audio_init did not succeed.
  int audio_get_volume(void);
  // audio_stats_t gains: uint32_t saves, save_errors;  // volume file writes

  // sdk/include/ace/audio.h (added)
  // The master volume, 0-100. ENODEV: no audio (the mixer did not start).
  int ace_audio_volume(void);
  // Sets the master volume, 0-100 (quiet to full); applies at once, saved
  // on the SD card about a second later. EINVAL: out of range. ENODEV: no
  // audio.
  int ace_audio_set_volume(int v);
  ```
  `sdk/symbols.txt`, in the `# <ace/audio.h>` block: `ace_audio_volume
  proc_ace_audio_volume`, `ace_audio_set_volume proc_ace_audio_set_volume`.
- Save task: `audio_save`, 2560-byte stack, priority 2, no core pinning,
  created by `audio_init` after the mixer task. Loop:
  ```c
  for (;;) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);           // a change
      while (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) > 0) {}  // quiet 1 s
      int v = audio_get_volume();
      if (v != last_saved) { write; count saves or save_errors; last_saved = v on success }
  }
  ```
  `last_saved` starts at the value read at boot, so setting back to it
  writes nothing. `audio_set_volume` sets the target and
  `xTaskNotifyGive(save_task)`; it never touches the file. A write error:
  `ESP_LOGW("audio", "volume not saved to %s: %s", ...)` once per failed
  write.

## Steps

1. `kernel/audio/volume.c` (new): move 11.2c's volume file read and write
   out of `mixer.c` into it (`int volume_load(void)`, `esp_err_t
   volume_save(int v)`, private header `kernel/audio/volume.h`), plus the save
   task and `volume_start_saver(int initial)` called by `audio_init`. Only
   `mixer.c` owns the target gain; `audio_set_volume` stays there (range
   check, INVALID_STATE before init, then notify through `volume.h`).
   If 11.2c's code differs from this shape, keep its structure and only add
   the task; note it in the commit message.
2. `kernel/audio.h`: the comments above; stats fields. kshell
   (`kernel/kshell/kshell_audio.c`): the mixer line gains `saves N, save
   errors N`; `audio volume N` no longer prints `not saved` (the save is
   later). Note: kshell freezes the save task too, so a set in kshell is
   written ~1 s after leaving.
3. `kernel/proc/proc_ace_audio.c`: `proc_ace_audio_volume` (-1 → errno
   `ENODEV`) and `proc_ace_audio_set_volume` (`ESP_ERR_INVALID_ARG` →
   `EINVAL`, `ESP_ERR_INVALID_STATE` → `ENODEV`). Symbols and the SDK header
   as in Decisions.
4. `programs/sh/volume/volume.c`:
   - no argument: print `ace_audio_volume()` and a newline;
   - `N` (digits only): set N; out of 0-100 is passed through, so the kernel's
     `EINVAL` reports it (`volume: Invalid argument`, exit 1);
   - `+N` / `-N` (digits after the sign): current + or - N, clamped to
     0-100, then set;
   - anything else, or more than one argument: `usage: volume [N|+N|-N]` to
     stderr, exit 2;
   - a failed call: `volume: <strerror>` to stderr, exit 1. Setting prints
     nothing.
   Parse with `strtol` and check the end pointer. Check `rom.cmake` picks the
   folder up; add `volume` to `programs/README`'s list.
5. Tests:
   - Board, `test/board/audio.t` (from 11.3a), appended:
     ```
     $ volume 30
     $ volume
     30
     $ volume +5
     $ volume
     35
     $ volume -50
     $ volume
     0
     $ volume +200
     $ volume
     100
     $! volume 101
     volume: Invalid argument
     ? 1
     $! volume x
     usage: volume [N|+N|-N]
     ? 2
     $! volume 1 2
     usage: volume [N|+N|-N]
     ? 2
     $ volume 40
     $ sleep 2
     $ cat /sd/var/volume
     40
     $ volume 50
     ```
     (Check the `.t` syntax for `$!` with `? N` in `test/board/README.md`;
     if `$!` reads the status from `$?`, use `$ volume 101` with `? 1`.)
   - Board, `test/board/test_kshell.py`: 11.2c's `test_audio_mixer` drops
     its `not saved` allowance. New `test_audio_volume_save`: enter, read
     `saves` from `audio`; `audio volume 31` ... `audio volume 40` (10
     sets); leave; sleep 2 s; enter; `saves` grew by exactly 1 and
     `audio` shows `volume 40`; `audio volume 50`; leave.
   - No host test: the new logic is a FreeRTOS loop and a small `main`.
   - Run `make test`, `make board-test BOARD_TEST_ARGS="audio.t
     test_kshell.py"`, then the full battery once.
   - `.claude/COVERAGE.md`: both board tests; "Checks by hand": `volume 10`
     then `volume 100` while `pcmtest` or a synth note plays changes the
     loudness without a click; the volume survives a reboot (wait 2 s first).
6. Docs (same commit):
   - `doc/developer/ace/ace-audio.md`: `ace_audio_volume`,
     `ace_audio_set_volume` (the saving delay, errors).
   - New `doc/user/apps/shell/volume.md` (follow `i2c.md`), listed with the
     shell programs (their README and `doc/README.md`'s tree).
   - `doc/internals/modules/kernel-audio.md`: the deferred save, the
     `audio_save` task, the new stats.
   - `doc/user/kshell.md`: the `saves` fields; `audio volume` saves later.
   - The page that lists `/sd`'s layout (11.2c added `/sd/var/volume`):
     saved about a second after a change.
   - `.claude/modules/kernel/audio.md` Code map: `volume.c`/`volume.h`;
     the status line: API adds volume (11.3d).
7. Commit (`git add -A`, "Audio: 11.3d master volume API, volume command,
   deferred save"), delete this plan file in the same commit, move 11.3d to
   Part 2 of `TASKS.md`. Push.

## Open

- A reboot within 1 s of a change loses it (OPEN_QUESTIONS "Volume save
  delay"). A shutdown hook could flush it if one appears.
- No change notification: a second program (11.8's slider) learns of a
  `volume` command's change only when it reads again.
