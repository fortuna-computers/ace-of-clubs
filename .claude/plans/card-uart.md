# Plan: the graphics card's serial line on its own pin (16.8b)

## Goal

The card's TX stops sharing GPIO 44 (U0RXD) with the CH340 bridge: it moves to
GPIO 1, read as UART1 RX, and the kernel feeds what arrives there to the same
TTY as UART0. Expected effect: the UART input garbling (OPEN_QUESTIONS "UART
garbling and the shared GPIO44") goes away. One bench session does the code,
Andre's rewire and the run that both accepts the code and tests the cause.

## Decisions

DECISIONS "Graphics card serial on its own pin (16.8)" holds the what and why.
What the code needs beyond it:

- `kernel/drivers/tty/tty_uart.c`: `#define CARD_UART UART_NUM_1`,
  `#define CARD_RX_GPIO 1`. UART1 is receive-only: `uart_set_pin(CARD_UART,
  UART_PIN_NO_CHANGE, CARD_RX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE)`,
  same `uart_config_t` as UART0 (115200 8N1), `uart_driver_install(CARD_UART,
  UART_RX_BUFFER, 0, 0, NULL, 0)`.
- Then `gpio_pullup_en(CARD_RX_GPIO)`: `uart_set_pin` routes an RX pin through
  the GPIO matrix without a pull-up while awake (IDF
  `components/esp_driver_uart/src/uart.c` ~1045-1056, only a sleep pull-up),
  and an unwired GPIO 1 must read as an idle line, not noise. With it the code
  is harmless before the rewire.
- `rx_task(void *arg)` gets the port as its argument (`(uart_port_t)(intptr_t)arg`)
  and is started twice: `tty_uart_rx` (UART0) and `tty_card_rx` (UART1). The
  body stays as it is (escape-sequence wait included: each port keeps its own
  sequences whole). Both call `tty_input`, which takes the TTY's lock
  (`tty.c:324-334`), as the debug USB input already does
  (`tty_usb_input.c:24`). No change to `tty_backend.h` or `tty.h`; the UART
  backend's `write` stays UART0 only (GPIO 43 feeds both the CH340 and the
  card's RX).
- UART1 is set up after UART0 is attached. A UART0 failure returns its error
  as today; a UART1 failure (setup or task) must not take the serial terminal
  down: log `ESP_LOGE(TAG, "UART1 (card input) setup failed: %s", ...)` and
  return `ESP_OK`.
- Boot log line: `card input on UART1 (GPIO 1)`. The TTY mirror does not tag
  which source a byte came from.
- `kernel/kshell/kshell_con.c`: a second `uart_dev_t *const card_uart =
  UART_LL_GET_HW(UART_NUM_1)`; `raw_byte` polls it after UART0
  (`kshell_con.c:151`), before the debug USB port. `kshell_con_start`/`stop`
  (`kshell_con.c:272-295`) turn UART1's RX interrupt off and on with UART0's
  (log on failure the same way). The size query's answer then arrives through
  UART1 and is read as before.

## Steps

1. `tty_uart.c`: the port-parameter `rx_task`, UART1 setup with the pull-up,
   the second task, the log line. `make` builds.
2. `kshell_con.c`: poll UART1, interrupt off/on. `make test` passes (no host
   test covers these files; nothing to add there).
3. Flash and run a few board files with the wire still on GPIO 44 (`sh.t`,
   `wm.t`): nothing changes (the pull-up keeps UART1 quiet).
4. **Stop and ask Andre to move the card's TX wire from GPIO 44 to GPIO 1**
   (on the DevKitC-1 header next to 44; he checks the silkscreen). Wait for
   his OK.
5. Make sure the board has Wi-Fi on (`wifi.enabled`), then run the full
   battery (`make board-test`).
6. Read the result:
   - The runner's summary says `graphics card: yes, RxC` (the card's size
     answer came through UART1, `test/board/run.py:436-440`), and the 25
     `needs card` files ran.
   - The `N typed lines came back garbled` warning (`run.py:748`) is absent
     or N <= 2 (the 2026-12-18 run had 13).
   - If both hold: commit 16.8b. If the card is not detected: debug UART1
     (wire, pin, pull-up) before anything else. If the card is detected but
     garbling stays: still commit 16.8b (the wiring is right either way), say
     so to Andre, and mark 16.8c dropped in TASKS.md; the open question stays.
7. Hand checks with Andre (add to COVERAGE "Checks by hand"): `[init]
   session = sh`, type on the card's keyboard in sh; press BOOT and type in
   kshell on the card's keyboard; change the card's font and see `winsize`
   follow.
8. Docs (same commit), see below. Update `.claude/modules/kernel/terminal.md`
   (the GPIO 44 note becomes "fixed by 16.8b") and its Code map if it lists
   `tty_uart.c`'s tasks.

## Tests

- No new host test (hardware glue).
- Board: the full battery as the acceptance (step 6); `test_kshell.py` still
  runs with Wi-Fi off until 16.8c.
- Corner cases to watch in the run's log: typing on both sides at once is
  merged per chunk (both tasks hold the TTY lock per `tty_input`), not per
  byte; a size report and a typed line arriving together stay whole because
  each task waits for its own escape sequence.

## Doc pages to update

- `doc/internals/hardware.md`: pinout row for UART1 RX (GPIO 1, from the
  card's TX); the UART0 row loses the "shared" note; the block diagram shows
  the card's serial wires.
- `doc/internals/graphics-card.md`: the connection diagram gets
  `GPIO 43 TX ---->` (card RX, shared with the CH340, listen-only) and
  `GPIO 1 RX <----` (card TX).
- `doc/internals/drivers/drv-tty.md`: the backend text (UART0 output, input
  from UART0 and UART1).
- `doc/internals/modules/kernel-kshell.md`: kshell reads UART0 and UART1.
- `doc/user/oddities.md` "The serial link": keep for now (16.8c removes it
  once confirmed).

## Open

- Nothing provisional. 16.8c (removing the workarounds) waits for two clean
  full battery runs after this one.
