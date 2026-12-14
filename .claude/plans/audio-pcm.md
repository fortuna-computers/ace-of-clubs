# Plan: PCM streams (11.3c1, 11.3c2)

Two DEVELOP sessions, one commit each. Both need 11.2c (mixer,
`kernel/audio.h`) and 11.3a (`proc_ace_audio.c`, `sdk/include/ace/audio.h`,
`audio.t`): read `kernel/audio.h` first; if `audio_beep` isn't in it, stop.
11.3b (synth) is not needed; if it is in the tree, add next to its code.

## Goal

Programs play raw PCM: `ace_pcm_open(rate, bits, channels)` gives a
write-only fd; `write` converts the samples to 44.1 kHz stereo 16-bit and
queues them for the mixer; at most 2 streams at once. 11.3c1 builds the
kernel side (conversion, ring, mixer source, kernel API); 11.3c2 the fd
kind, the program call and a test program.

## Decisions

- `.claude/modules/kernel/audio.md`: DECISIONS "PCM streams as built
  (11.3c)" (this plan's choices), "Audio API and beep (11.3a)" (the fd
  shape), "PCM streams", "Mixer (11.2c)" (the source interface), "Master
  volume only". `.claude/modules/kernel/files.md` for file kinds
  (`file_mq.c` is the model).
- What the code needs beyond the entries:
  ```c
  // kernel/audio.h (added, 11.3c1)
  #define AUDIO_PCM_STREAMS 2
  #define AUDIO_PCM_FRAMES  8192      // ring per stream, output frames
  typedef struct audio_pcm audio_pcm_t;
  // A stream of rate Hz (8000..48000), bits 8 (unsigned) or 16 (signed LE),
  // channels 1 or 2. ESP_ERR_INVALID_ARG, ESP_ERR_NOT_FOUND (both streams
  // busy, incl. draining), ESP_ERR_INVALID_STATE (mixer not started).
  esp_err_t audio_pcm_open(uint32_t rate, int bits, int channels, audio_pcm_t **out);
  // Converts and queues as many whole input frames of buf as fit; keeps a
  // trailing partial frame (<= 3 bytes). Never blocks. Returns bytes taken
  // (0 when the ring is full). Wakes the mixer when it queued frames.
  size_t audio_pcm_write(audio_pcm_t *s, const void *buf, size_t len);
  // Free output frames in the ring.
  size_t audio_pcm_space(const audio_pcm_t *s);
  // Called by the mixer whenever space reaches AUDIO_PCM_FRAMES/4 from
  // below (and at close's end); task context, must not block. NULL: none.
  void audio_pcm_set_space_hook(audio_pcm_t *s, void (*hook)(void *arg), void *arg);
  // Stops taking writes; what is queued plays out, then the slot frees
  // itself. Returns at once. s is invalid after.
  void audio_pcm_close(audio_pcm_t *s);
  // audio_stats_t gains: int pcm_open; /* streams open or draining */
  //                      uint32_t pcm_underruns; /* frames played as silence */
  ```
  `file.h` (11.3c2): `int file_open_pcm(audio_pcm_t *s, file_t **out);`
  (takes over s; -ENOMEM leaves s the caller's). `file_own.h` union gains
  `struct { struct audio_pcm *s; int flags; SemaphoreHandle_t space; } pcm;`.
  `sdk/include/ace/audio.h`: `int ace_pcm_open(uint32_t rate, int bits, int channels);`
  → fd, or -1 with `EINVAL`, `EBUSY`, `ENODEV`, `EMFILE`.
- Ring: single producer (writer, under the stream's own mutex, since two
  threads may share an fd) and single consumer (mixer), head/tail as
  `uint32_t` read/written with `__atomic` acquire/release; no lock in the
  mixer. Rings (`int16_t[2*AUDIO_PCM_FRAMES]`, 32 KB each) are allocated
  in PSRAM by `audio_init`. Slot states `FREE`, `OPEN`, `DRAINING`
  (atomic); `open` takes a `FREE` slot under a spinlock; the mixer moves
  `DRAINING` with an empty ring to `FREE`.
- Conversion (`pcm_conv.c`, pure C): step Q16 = `rate * 65536 / 44100`;
  output frame = linear interpolation between the previous and current
  input frame at the fractional phase; the previous frame and phase carry
  across writes; the first frame of a stream interpolates from silence
  (0). 8-bit: `(x - 128) << 8`. Mono → same sample on L and R. At 44100
  the step is exactly 1.0, so the output equals the input (test it).
- Mixer fill per stream: adds `min(queued, nframes)` frames; for an `OPEN`
  stream with fewer than `nframes` queued that had played before (not the
  first block after open), counts the missing frames in `pcm_underruns`.
  Active = it added at least one frame. `DRAINING` + empty → `FREE`, call
  the hook. Space crossing `AUDIO_PCM_FRAMES/4` from below → the hook.
- The hook (11.3c2's `file_pcm.c`): `xSemaphoreGive(space)` and
  `file_poll_wake()`; both non-blocking.

## ~~11.3c1: kernel side (S-M)~~ (done)

1. `kernel/audio/pcm_conv.c` + `pcm_conv.h` (private, pure C):
   ```c
   typedef struct { uint32_t step_q16, phase_q16; int16_t prev[2]; int bits, channels;
                    uint8_t part[4]; int part_len; } pcm_conv_t;
   bool pcm_conv_init(pcm_conv_t *c, uint32_t rate, int bits, int channels); // false: bad args
   // Converts input bytes into at most out_max output frames (L,R int16).
   // Returns output frames made; *used = input bytes consumed (whole input
   // frames, plus a carried partial frame). Stops before an input frame
   // whose output would not fit.
   size_t pcm_conv_run(pcm_conv_t *c, const uint8_t *in, size_t len, size_t *used,
                       int16_t *out, size_t out_max);
   ```
   And the ring helpers (`pcm_ring_t`, `pcm_ring_space/queued/push/pop_add`)
   in `pcm_ring.c` + `.h`, also pure C (the atomics are GCC builtins, fine
   on the host). `pop_add` adds frames into the mixer's `int32_t *acc`.
2. `kernel/audio/pcm.c`: the slots, `audio_pcm_*`, the mixer source
   (`pcm_init()` called by `audio_init` like `beep_init`, registering one
   source `"pcm"` that serves both slots), the stats. A per-stream mutex
   guards `pcm_conv_t` and the producer side. Errors log with `ESP_LOGW`
   naming the call and arguments. `ESP_LOGI` once: "pcm: 2 streams, 8192
   frames each".
3. kshell `kernel/kshell/kshell_audio.c`: the mixer line gains `pcm N/2,
   underruns N`. `audio pcmtest`: opens a stream at 22050 Hz 8-bit mono,
   writes 0.5 s of a 440 Hz square (built in a small buffer, looped until
   `audio_pcm_write` stops taking bytes, i.e. ~186 ms fit), closes it; prints
   `pcmtest: queued N frames, plays after kshell exits`. Help row.
4. Host tests `kernel/audio/test/test_pcm.c` (add to `test/host.mk` like
   `test_mq_buf`: `pcm_conv.c pcm_ring.c`, `-I . -I audio`):
   - 44100 16-bit stereo: output == input, frame for frame;
   - 44100 mono: L == R == input; 8-bit: 0 → -32768, 128 → 0, 255 → 32512;
   - 22050 → twice the frames (±1), midpoints are averages; 48000 → 44100
     frames per 48000 in (±1); 8000 and 11025 counts too;
   - chunking: the same input converted in one write and in writes of 1, 3
     and 1000 bytes gives identical output (phase and partial frames carry);
   - `out_max` smaller than needed: stops, `used` points at the first
     unconverted input frame, and a second call continues exactly;
   - bad args: rate 7999, 48001, bits 12, channels 0/3 → false;
   - ring: push to full, space 0; pop_add adds (not overwrites) into acc;
     wrap-around keeps order; pop past empty adds only what was there.
   - Board: `test/board/test_kshell.py` `test_audio_pcm`: enter; read
     `blocks`, `underruns`; `audio pcmtest`; leave; sleep 1 s; enter;
     `pcm 0/2`, blocks grew by ≥ 30 (~186 ms queued = 32 blocks). Leave.
5. Docs: `doc/internals/modules/kernel-audio.md` (from `audio.h`'s
   comments): the PCM API; `doc/user/kshell.md`: `audio pcmtest`, the
   line's new fields. `.claude/modules/kernel/audio.md` Code map: `pcm.c`,
   `pcm_conv.c/h`, `pcm_ring.c/h`, `test/test_pcm.c`. `.claude/COVERAGE.md`:
   the host and board tests; "Checks by hand": `audio pcmtest` sounds a
   short tone, no click at its end.
6. Run `make test`, `make board-test BOARD_TEST_ARGS="test_kshell.py"`.
   Commit ("Audio: 11.3c1 PCM streams, kernel side"), move 11.3c1 to Part 2
   of `TASKS.md`, keep this plan file (11.3c2 still needs it; strike the
   11.3c1 section's heading with "(done, <commit>)"). Push.

## 11.3c2: the fd and programs (M)

1. `kernel/file/file_pcm.c` (model: `file_mq.c`): ops `write` (loop:
   `file_wait_go_on()` else `-EINTR`; `audio_pcm_write`; done when all
   taken; with `O_NONBLOCK` return what was taken, or `-EAGAIN` if 0; else
   `xSemaphoreTake(space, 100 ms)` and retry), `read` → `-EBADF`, `lseek` →
   `-ESPIPE`, `close` → `audio_pcm_close` + delete the semaphore (clear the
   hook first), `stat` (`S_IFCHR | 0222`, size 0), `poll` (POLLOUT when
   `audio_pcm_space >= AUDIO_PCM_FRAMES/4`), `flags` (`O_WRONLY` +
   O_NONBLOCK), `set_nonblock`. `file_open_pcm` in `file.h` with a comment
   in the style of `file_open_mq`. Add `file_pcm.c` to `file_own.h`'s list.
2. `kernel/proc/proc_ace_audio.c`: `int proc_ace_pcm_open(uint32_t rate,
   int bits, int channels)`: `audio_pcm_open` (INVALID_ARG → EINVAL,
   NOT_FOUND → EBUSY, INVALID_STATE → ENODEV), `file_open_pcm`,
   `proc_fd_add` as `proc_mq_open` does (`proc/proc_mq.c:61-73`; on failure
   `file_close`). `sdk/symbols.txt`: `ace_pcm_open proc_ace_pcm_open` in the
   `<ace/audio.h>` block; the prototype in `sdk/include/ace/audio.h`.
3. `programs/tests/pcmtest/pcmtest.c` (model: `mqtest`, prints `ok`/`FAIL`
   lines and a final count): bad args (7999, 48001, bits 12, channels 3 →
   EINVAL); two opens ok, third → EBUSY; `read` → EBADF, `lseek` → ESPIPE;
   blocking: 1 s of 22050 Hz 16-bit mono written in 1000-byte pieces takes
   0.7-1.1 s of wall time (the ring holds ~0.19 s); odd sizes (writes of 1
   and 3 bytes) return their length; `O_NONBLOCK` (fcntl) on a full stream
   → a short write then EAGAIN; `poll` POLLOUT on a fresh stream at once,
   and on a full one within 200 ms; after `close` of both, a new open
   succeeds within 300 ms (drain). Mode `pcmtest tone` plays 2 s of 440 Hz
   at 44100 stereo for the ear.
4. Board `test/board/audio.t` (from 11.3a): `$ pcmtest` ends with `0
   failed` (read `test/board/README.md` for the form); after it, kshell or
   `test_kshell.py` not needed.
5. Docs: `doc/developer/ace/ace-audio.md`: `ace_pcm_open` (formats, rates,
   blocking, O_NONBLOCK, poll, close drains, EBUSY/EINVAL/ENODEV, level is
   full scale before the master volume) with a short example (if the
   page's examples are built by `make examples-test`, add it there);
   `doc/internals/filesystems.md` or wherever file kinds are listed
   (`grep -rl "message queue" doc/internals`): the PCM file kind;
   `.claude/modules/kernel/files.md`: the kind in the kinds list;
   `.claude/modules/kernel/audio.md` Code map: `file_pcm.c`,
   `proc_ace_audio.c`'s new call, `pcmtest`; `programs/README` if it lists
   test programs; `.claude/STATUS.md` Notes' test program list: `pcmtest`.
   `.claude/COVERAGE.md`: `pcmtest`; "Checks by hand": `pcmtest tone`
   sounds clean (no crackle = no underruns: `audio` in kshell after).
6. Run `make test`, `make board-test BOARD_TEST_ARGS="audio.t"`, then the
   full battery once. Commit ("Audio: 11.3c2 PCM stream fds, ace_pcm_open"),
   delete this plan file in the same commit, move 11.3c2 to Part 2. Push.

## Open

- PCM level: full scale before the master volume, so a loud WAV is far
  louder than the beep (±8000) and the limiter pumps when both play.
  OPEN_QUESTIONS "PCM level". Revisit when heard (11.10).
- 186 ms ring: fine for music; a game wanting lower latency writes small
  chunks and keeps the ring shallow itself. A size option only if needed.
