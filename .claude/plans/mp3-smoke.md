# Plan: minimp3 smoke test (11.11a)

One DEVELOP session, one commit, then **stop and report to Andre**
(minimp3 has never run on this board). Needs nothing from 11.10 or the
audio tasks: it only decodes, it does not play.

## Goal

Vendor minimp3 into `sdk/mp3/`, decode a real MP3 on the board, and
measure what 11.11b and c depend on: decode time per frame (is real-time
44.1 kHz stereo comfortable?) and the stack it needs.

## Decisions

- `.claude/modules/apps/player.md`: "MP3 playback (11.11)".
- Andre approved minimp3 as a new dependency (2026-12-14).

## Steps

1. `sdk/mp3/minimp3.h`: the upstream header unchanged, from
   https://github.com/lieff/minimp3 (latest `master` commit; only
   `minimp3.h`, not `minimp3_ex.h`). `sdk/mp3/LICENSE` (upstream's CC0
   text). `sdk/mp3/README.ace` (model: `sdk/md4c/README.ace`): source URL,
   commit hash, date, "unchanged", the build defines used
   (`MINIMP3_ONLY_MP3`, `MINIMP3_NO_SIMD`, no `MINIMP3_FLOAT_OUTPUT`).
2. Fixtures: `programs/tests/make_tone_mp3.sh` (checked in, run once by
   hand on the PC; ffmpeg is a host tool, not a build dependency):
   ```sh
   ffmpeg -f lavfi -i "sine=frequency=440:sample_rate=44100:duration=1" \
       -ac 1 -c:a libmp3lame -b:a 64k tone.mp3
   ffmpeg -f lavfi -i "sine=frequency=440:sample_rate=44100:duration=3" \
       -ac 2 -c:a libmp3lame -b:a 128k tone128.mp3
   ```
   Commit `programs/tests/tone.mp3` (~8 KB, kept for `audio.t` in 11.11c)
   and `tone128.mp3` (~48 KB, stereo, the speed case); install both like
   `hello.txt` (ROM `tests` folder, `kernel/main/rom.cmake:203`).
3. `programs/tests/mp3smoke/mp3smoke.c` (~80 lines): `mp3smoke file`
   reads the whole file into a malloc'd buffer, skips an ID3v2 tag if
   present (10-byte header, syncsafe size), and loops
   `mp3dec_decode_frame` (one `.c` defines `MINIMP3_IMPLEMENTATION` plus
   the two defines above before including). Prints: hz, channels,
   bitrate of the first frame, frames decoded, samples per channel,
   total decode time and µs per frame (`clock_gettime(CLOCK_MONOTONIC)`),
   and the real-time factor (audio seconds / decode seconds). Exit 1 with
   a message if no frame decodes.
   Register it in `kernel/main/rom.cmake` like the other test programs;
   `set(program_stack_size_mp3smoke 32768)`. Add `-I` for `sdk/mp3` the
   way `ACE_ZLIB`'s include dir is added for its users (`sdk/ace.mk:65`,
   `sdk/ace-program.cmake:77`); a full `ACE_MP3` variable is 11.11b's.
4. Build, flash, run on the board (debug USB, `kshell-drive.sh` or the
   shell): `tests/mp3smoke <tests>/tone.mp3` and `.../tone128.mp3`. Read
   the stack use from the exit log line (`used N of 32768 bytes of
   stack`). Also check the first 8 decoded samples look like a sine
   (print them).
5. Report to Andre in the session and in the commit message: µs/frame
   and real-time factor for both files, stack used, `mp3smoke`'s ELF
   size. Rule of thumb: a 44.1 kHz stereo frame is 26.1 ms of audio; under
   ~8 ms per frame (RT factor > 3) is comfortable next to the WM; slower
   means 11.11b needs a rethink (e.g. the stack in internal RAM), so stop.
6. `make test` (nothing new, but the tree must pass). Commit ("SDK:
   11.11a vendor minimp3, mp3smoke board measurement"), mark 11.11a done
   in `TASKS.md`, delete this plan. Push. `mp3smoke` stays as a test
   program (cheap to rerun after compiler or clock changes).

## Tests

The board run above is the test; no host test (11.11b adds them). Not in
the battery.

## Open

- If the stack measured is well under 16 KB, 11.11b may lower the
  recommended stack to 16 KB (internal RAM, faster); note the number.
