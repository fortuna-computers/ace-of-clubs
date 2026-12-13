# Running the board test battery by hand

What each test file checks: `.claude/COVERAGE.md`. How the runner works and how to write tests: `test/board/README.md`.

Before you start:
- The board is on the bench, with both USB cables (UART and USB) plugged in
  and an SD card inserted.
- Nothing else has the UART port open (close `make serial` / picocom).
  `make monitor` on the USB port can stay open, but then the runner can't
  read panics.
- Python 3 with pyserial (`python3 -c "import serial"`). No ESP-IDF needed.
- Flash the firmware you want to test first (`make flash` in `kernel/`).
- Don't type on the board's keyboard while it runs: those keys reach sh too.

Commands, from `kernel/`:

| Command | What it does |
|---|---|
| `make board-test` | everything except the destructive tests (~3 min) |
| `make board-test BOARD_TEST_ARGS="sh vi"` | only `sh.t` and `test_vi.py` (names without `.t` / `test_`) |
| `make board-test BOARD_TEST_ARGS="-v lua"` | list every test, passed ones too |
| `make board-test BOARD_TEST_ARGS="--destructive destructive"` | only the destructive tests |
| `make board-test BOARD_TEST_ARGS="--destructive"` | everything |

Or call the runner directly (from the repo root):

    test/board/run.py                    # same as make board-test
    test/board/run.py fs programs        # some files
    test/board/run.py --no-reset sbase   # no reset between files (faster)
    test/board/run.py --cmd 'ls /sd'     # reset, run one sh command, print it and its status

Reading the result:
- Each file name is printed, then one line per failure, with what was expected
  and what came back (`-v` also prints `ok` lines).
- If the board crashed, the failure shows the panic lines from the debug log,
  and the runner resets the board and goes on.
- The last line is the summary: passed, failed, skipped, seconds, and whether
  the graphics card answered. Exit status: 0 if nothing failed.
- `warning:` lines report odd things seen outside the tests (e.g. a boot that
  asked for the date).
- The raw traffic of both ports is in `test/board/out/uart.log` and
  `debug.log`, overwritten by each run.

Typed input is echo-checked: the runner types each sh line in 32-byte chunks
with an 8 ms idle gap, without Enter, compares sh's echo with it and, on a
mismatch (bytes garbled on the UART link; see STATUS), clears the line and
types it again (5 tries). The summary counts the retyped lines (5-19 a run is
normal). Keys sent with `b.send()` (vi, the Lua REPL) and lines over sh's 510
bytes aren't checked. Details: `test/board/README.md`.

The tests work in `/sd/tmp/bt`, which is emptied at the start of each file
and left there afterwards (for inspection).
