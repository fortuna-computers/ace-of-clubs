# Plan: `play`, the text WAV player (11.10b)

One DEVELOP session, one commit. Needs 11.10a (`sdk/wav/wav.h`, plan
[`wav-lib.md`](wav-lib.md)) and 11.3c2 (`ace_pcm_open` in `sdk/include/ace/audio.h`, plan
[`audio-pcm.md`](audio-pcm.md)): check that both exist first; if either is missing, stop.

## Goal

`play [-q] file.wav...` plays WAV files from the shell, with a progress
line and a few keys.

## Decisions

- `.claude/modules/apps/player.md`: "WAV playback (11.10)" (output,
  keys, exit status). `.claude/modules/kernel/audio.md`: "PCM streams as
  built (11.3c)" (the fd: blocking write, `O_NONBLOCK`, poll, close
  drains, `EBUSY` with both streams busy).
- What the code needs beyond the entries:
  - Pure core `programs/sh/play/play_core.[ch]` (no ace calls, host-tested):
    ```c
    // "3:25", "1:02:03" past an hour; frames at rate.
    void play_fmt_time(char *out, size_t n, uint32_t frames, uint32_t rate);
    // "44100 Hz, 16-bit, stereo, 3:25" (src_bits; "float" for src_float;
    // "mono"/"stereo"/"N channels" from src_channels).
    void play_fmt_info(char *out, size_t n, const wav_info_t *info);
    // Seek target from the current frame by delta seconds, clamped to
    // [0, frames].
    uint32_t play_seek_target(uint32_t cur, int delta_s, uint32_t rate, uint32_t frames);
    // Keys from raw terminal bytes: PLAY_KEY_PAUSE (' '), _LEFT/_RIGHT
    // (ESC [ D / ESC [ C), _NEXT ('n'), _QUIT ('q'), _NONE. Feed byte by
    // byte; keeps escape state in *st.
    int play_key_feed(int *st, unsigned char c);
    ```
  - Ring depth constant for the position: `PLAY_RING_FRAMES 8192`
    (the kernel's `AUDIO_PCM_FRAMES`, 186 ms at 44.1 kHz output; in input
    frames it is `8192 * rate / 44100`). Position shown = frames fed minus
    that, floored at 0.
  - Loop per file: `wav_open`, print the info line (`name: ...`) unless
    `-q`, `ace_pcm_open(info.rate, 16, info.channels)` with `O_NONBLOCK`
    set by `fcntl`, then `poll` on the PCM fd (POLLOUT, skipped while
    paused) and stdin (POLLIN, when a tty) with a 250 ms timeout; on
    POLLOUT read 1024 frames from the reader (keep the unwritten rest
    for the next round) and `write`; on a key act; every second (when
    stdout is a tty and not `-q`) redraw `\r1:02 / 3:25` (plus
    ` [paused]` while paused, cleared with spaces). At the end: `close`
    the fd (the tail drains on its own), print `\n`.
  - Seek: `wav_seek`, drop the unwritten rest; the ring still plays its
    ~0.19 s of old sound (accepted).
  - Raw mode only when stdin is a tty: `tcgetattr`, clear `ICANON` and
    `ECHO`, keep `ISIG` (Ctrl-C stops `play`; restore the mode in an
    `atexit` handler and in the normal path). See
    `doc/developer/examples/ex-key.md` for the pattern.
  - Errors on stderr, `play: name: message`: `wav_open`'s errno
    (`EINVAL` → "not a WAV file", `ENOTSUP` → "unsupported format",
    else `strerror`), `ace_pcm_open`'s (`EBUSY` → "audio busy",
    `ENODEV` → "no audio"); `ENODEV` stops `play` (exit 1) since no
    other file can play either. Usage (no files, unknown option) →
    `usage: play [-q] file...`, exit 2.

## Steps

1. `programs/sh/play/play.c` and `play_core.[ch]`, built like the other
   shell programs (model: `programs/sh/ping/`, its sources plus
   `ACE_WAV`). Register it where the ROM build lists shell programs
   (`kernel/main/rom.cmake`; follow how `ping` is listed).
2. `programs/tests/tone.wav`: 0.5 s, 8000 Hz, 8-bit mono, 440 Hz sine at
   half scale (4,044 bytes), made once by
   `programs/tests/make_tone_wav.py` (standard library `wave`, checked
   in next to it); installed like `hello.txt`.
3. Host tests `programs/sh/play/test/test_play.c` in `test/host.mk`:
   time format (0, 59 s, 60 s, 3:25, 1:02:03; rates 8000 and 44100), info
   line (16-bit stereo, 8-bit mono, float, 6 channels), seek target
   (clamps at 0 and the end), key parser (space, `n`, `q`, ESC [ C,
   ESC [ D, a lone ESC then `x` → NONE, ESC [ A → NONE).
4. Board test `test/board/audio.t` (from 11.3a; form in
   `test/board/README.md`): `play -q <tests>/tone.wav; echo $?` → `0`;
   `play -q /nope.wav; echo $?` → the error line and `1`; `play -q
   <tests>/hello.txt; echo $?` → `not a WAV file` and `1`; `play; echo $?`
   → usage and `2`. Use the tests folder's real path (it may have moved
   with 1.7: check `rom.cmake`).
5. Docs: `doc/user/apps/shell/play.md` (model: `ping.md`: usage, keys,
   output, exit status, formats via `doc/developer/wav.md`), linked from
   `doc/user/apps/shell/README.md` (or wherever shell programs are listed)
   and `doc/README.md`'s tree; `programs/README`'s list.
   `.claude/modules/apps/player.md` Code map: the `play` files and
   `tone.wav`. `.claude/COVERAGE.md`: `audio.t`'s new lines; "Checks by
   hand": `play` a 44.1 kHz stereo song sounds clean, pause/seek/`n` work,
   the progress line updates; how loud a WAV is next to a `beep` (OPEN_QUESTIONS "PCM level": tell Andre).
6. `make test`, `make board-test BOARD_TEST_ARGS="audio.t"`, then the full
   battery once. Commit ("Audio: 11.10b play, the text WAV player"),
   delete this plan, mark 11.10b done in `TASKS.md`. Push.

## Open

- Pause lags by up to the ring's ~0.19 s (no kernel pause call). Revisit
  only if it bothers in use.
