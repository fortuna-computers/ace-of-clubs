# FAILURE (2026-12-15, commit 184f05f)

- Host `make test`: green (toolchain-dependent test-sdk skipped in that shell).
- `make examples-test`: 30 Lua checked, 0 failed (C blocks skipped: no toolchain in that shell).
- `make board-test`: ABORTED. run.py produced no output for 10 min (normal ~4 min) and was killed by me. Not a test failure: likely a stuck board/UART (/dev/serial/by-id/usb-1a86_USB_Single_Serial_5CF9177568-if00). Needs a board reset and a rerun.
