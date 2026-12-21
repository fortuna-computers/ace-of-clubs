#!/usr/bin/env python3
"""Board test battery: drives Ace of Clubs over the UART terminal (sh) from the PC.

    test/board/run.py [options] [FILE...]

FILEs are test files in test/board/ (`*.t` transcripts, `*.py` interactive
tests); a bare name like `sh` or `sbase.t` works too. With no FILE, all of
them run, in name order. Each file starts from a fresh boot.

Options:
    --destructive   also run files marked `% destructive` (format, eject, clock, ...)
    --cmd COMMAND   reset, run one sh command, print its output and status, exit
    --gpu-clock KHZ set the graphics card link's SPI clock after every boot (kshell `gpu clock`)
    --probe         measure the cost of starting programs (README "Timing"), then exit
    --no-reset      don't reset before each file (faster when iterating on tests)
    --uart PORT     UART port (default: the CH340, /dev/serial/by-id/usb-1a86_*)
    -v              print every test, not only failures

Needs Python 3 and pyserial. Transcript format: see test/board/README.md.
Logs (both serial ports, raw) go to test/board/out/.
"""

import argparse
import glob
import importlib.util
import os
import re
import signal
import subprocess
import sys
import threading
import time

import serial

import timing

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
BAUD = 115200
WORKDIR = "/sd/tmp/bt"   # scratch directory on the card, emptied before each file

# Markers wrapped around each command. The quotes keep the typed line (which
# the line editor echoes) from containing the marker itself.
START_TYPED, START_SEEN = 'echo _BT""S_', "_BTS_"
END_TYPED, END_SEEN = 'echo _BT""E_$?', "_BTE_"

# sh's line editor holds up to 510 bytes (SH_LINE_MAX 512, less '\n' and '\0');
# a longer line is cut with a bell, so its echo can't be checked.
SH_EDIT_MAX = 510
RAM_DROP = 16 * 1024   # internal free RAM lost by a file before it counts as dirty (16.65b)
TYPE_TRIES = 5      # a typed line whose echo comes back wrong is typed again
CHUNK_GAP = 0.008   # seconds of idle line after each 32-byte chunk (see Board.send)

CSI = re.compile(r"\x1b\[[0-9;?]*[ -/]*[@-~]")


def clean(text):
    """Terminal output as plain lines: no escape sequences, no carriage returns."""
    text = text.encode("latin-1").decode("utf-8", "replace")
    return CSI.sub("", text).replace("\r", "")


class TestFailure(Exception):
    pass


class Skip(Exception):
    pass


class Timeout(TestFailure):
    """A wait that ran out (reported as a [timeout] failure)."""


class BoardCrash(Exception):
    pass


class Port:
    """A serial port read by a background thread into a growing buffer.

    With `reopen`, a port that disappears (the debug USB re-enumerates on every
    chip reset) is opened again when it comes back.
    """

    def __init__(self, pattern, log_path, baud=BAUD, reopen=False, quiet_lines=False):
        self.pattern = pattern
        self.baud = baud
        self.reopen = reopen
        self.quiet_lines = quiet_lines
        self.buf = bytearray()
        self.lock = threading.Lock()
        self.log = open(log_path, "wb")
        self.ser = None
        self.closing = False
        self._open()
        threading.Thread(target=self._reader, daemon=True).start()

    def _find(self):
        found = sorted(glob.glob(self.pattern))
        return found[0] if found else None

    def _open(self):
        path = self._find()
        if path is None:
            if self.reopen:
                return
            sys.exit(f"run.py: no serial port matches {self.pattern}")
        ser = serial.Serial()
        ser.port = path
        ser.baudrate = self.baud
        ser.timeout = 0.05
        if self.quiet_lines:
            # The CH340: both lines deasserted. On the DevKit's auto-reset circuit
            # an asserted DTR alone holds GPIO0 low (download mode on the next reset).
            ser.dtr = False
            ser.rts = False
        # The debug USB keeps the lines as the OS opens it (both asserted):
        # changing them one at a time resets the chip.
        ser.open()
        self.ser = ser

    def _reader(self):
        while not self.closing:
            if self.ser is None:
                time.sleep(0.2)
                try:
                    self._open()
                except (serial.SerialException, OSError):
                    self.ser = None
                continue
            try:
                data = self.ser.read(4096)
            except (serial.SerialException, OSError):
                if not self.reopen:
                    raise
                try:
                    self.ser.close()
                except Exception:
                    pass
                self.ser = None
                continue
            if data:
                with self.lock:
                    self.buf += data
                self.log.write(data)
                self.log.flush()

    def size(self):
        with self.lock:
            return len(self.buf)

    def text(self, start=0):
        with self.lock:
            # Latin-1 keeps one character per byte, so match offsets are byte offsets.
            return self.buf[start:].decode("latin-1")

    def write(self, data):
        if self.reopen and self.ser is None:
            # The debug USB port is gone while the chip resets; the reader reopens it.
            end = time.monotonic() + 15
            while self.ser is None and time.monotonic() < end:
                time.sleep(0.1)
            if self.ser is None:
                raise TestFailure("debug USB port not back")
            time.sleep(1)
        ser = self.ser
        try:
            ser.write_timeout = 2
            ser.write(data)
            ser.flush()
        except (serial.SerialException, OSError) as e:
            if not self.reopen:
                raise
            raise TestFailure(f"debug USB port write failed: {e}")

    def mark(self, note):
        self.log.write(b"\n#### " + note.encode() + b"\n")
        self.log.flush()


class Board:
    """The board seen from sh on the UART terminal."""

    def __init__(self, uart_pattern, out_dir):
        os.makedirs(out_dir, exist_ok=True)
        self.debug = Port("/dev/serial/by-id/usb-Espressif_*", os.path.join(out_dir, "debug.log"), reopen=True)
        # Opening the CH340 resets the board (its DTR/RTS lines glitch on open).
        self.uart = Port(uart_pattern, os.path.join(out_dir, "uart.log"), quiet_lines=True)
        self.boot_at = 0          # UART buffer offset of the last boot
        self.card = None          # graphics card answered (window size known)
        self.card_lost = None     # name of the file after which the card stopped answering
        self.file_needs_card = False  # the file being run has `% needs card`
        self.winsize = None
        self.gpu_clock = None     # --gpu-clock KHZ
        self.crashed = False      # set when a test saw a reboot: the next file resets
        self.warnings = []        # odd things seen outside the tests, for the summary
        self.boots = 0            # resets done (the first boot is not counted)
        self.boot_seconds = 0.0   # time from the RTS pulse to the synced prompt
        self.retyped = 0          # lines typed again after a garbled echo
        self.records = []         # one per command run (timing.py), for out/timing.tsv
        self.cur_file = "(runner)"  # file whose tests are running, for the records
        self.cur_line = None      # .t line of the case being run
        self.phase = "setup"      # "test", "health" or "setup": what the next records are
        self.py_outside = 0.0     # seconds in test_*.py tests outside run()
        self.type_seconds = 0.0   # enter()'s last result: typing time and retypes
        self.type_retypes = 0
        self.baseline = None      # health() right after the last boot
        self.fresh = False        # booted and nothing has run since
        self.dirty = None         # why the next file starts with a reset (None: clean)

    # --- low level --------------------------------------------------------

    def send(self, text, paced=True):
        """Type `text` on the UART. Paced: 32-byte chunks, each followed by
        an idle gap on the wire (CHUNK_GAP). A byte that arrives shortly
        (about 0.5 to 4 ms) after the line went idle is sometimes received
        with bits flipped, much more often with Wi-Fi on; back-to-back bytes
        fail later, once the bridge's stream starts to stutter, and bytes
        after a gap of 5 ms or more almost never (measured 2026-12-07,
        README "Typing"). Pacing keeps the gaps long; `enter` catches the
        rest by checking sh's echo."""
        data = text.encode() if isinstance(text, str) else text
        if not paced:
            self.uart.write(data)
            return
        for i in range(0, len(data), 32):
            chunk = data[i:i + 32]
            self.uart.write(chunk)   # returns once the bridge has it, not once it is sent
            if len(data) > 32:
                time.sleep(len(chunk) * 10 / BAUD + CHUNK_GAP)

    def wait_for(self, pattern, timeout, start=None, flags=0):
        """Wait until regex `pattern` appears in the UART text after `start`;
        return the match. Raises BoardCrash on a reboot, TestFailure on timeout."""
        if start is None:
            start = self.boot_at
        regex = re.compile(pattern, flags)
        end = time.monotonic() + timeout
        while True:
            text = self.uart.text(start)
            m = regex.search(text)
            if m:
                return m
            self.check_alive(start)
            if time.monotonic() > end:
                tail = clean(text[-300:])
                raise Timeout(f"timeout ({timeout} s) waiting for {pattern!r}; last output:\n{tail}")
            time.sleep(0.02)

    def check_alive(self, start=None):
        """Raise BoardCrash if the chip rebooted since `start`."""
        text = self.uart.text(self.boot_at if start is None else start)
        if "ESP-ROM:" in text:
            self.crashed = True
            raise BoardCrash("the board rebooted\n" + self.crash_reason())

    def crash_reason(self):
        text = clean(self.debug.text(max(0, self.debug.size() - 20000)))
        keep = [line for line in text.splitlines()
                if re.search(r"Guru|panic|abort|assert|Backtrace|rst:|watchdog|wdt|E \(", line, re.I)]
        return "debug log: " + ("\n  ".join(keep[-12:]) if keep else "(nothing about the crash)")

    def quiet(self, seconds=0.3, timeout=10):
        """Wait until the UART has been silent for `seconds`."""
        end = time.monotonic() + timeout
        last = self.uart.size()
        still = time.monotonic()
        while time.monotonic() < end:
            time.sleep(0.05)
            now = self.uart.size()
            if now != last:
                last, still = now, time.monotonic()
            elif time.monotonic() - still >= seconds:
                return

    # --- reset and sync ---------------------------------------------------

    def reset(self, sync=True):
        """Reset the chip with the CH340's RTS line (EN) and wait for sh's prompt."""
        self.uart.mark("reset")
        self.debug.mark("reset")
        t0 = time.monotonic()
        before = self.uart.size()
        self.uart.ser.rts = True
        time.sleep(0.1)
        self.uart.ser.rts = False
        booted = None
        try:
            self.after_boot(before, sync)
            booted = time.monotonic()
            if sync:
                self.apply_gpu_clock()
                self.baseline = self.health()
                self.fresh = True
        finally:
            self.boots += 1
            # The baseline health check is timed on its own (phase "health").
            self.boot_seconds += (booted or time.monotonic()) - t0

    def health(self):
        """(internal free bytes, process count, `config` text) as sh sees them now."""
        saved, self.phase = self.phase, "health"
        try:
            return self._health()
        finally:
            self.phase = saved

    def _health(self):
        out, _ = self.run("memwatch")
        m = re.search(r"internal free=(\d+) .*procs=(\d+)", out[-1] if out else "")
        if not m:
            raise TestFailure(f"memwatch printed an unexpected line: {out!r}")
        config, _ = self.run("config")
        return int(m.group(1)), int(m.group(2)), config

    def check_health(self, name):
        """Compare health() with the boot's baseline; return why the board is dirty
        (also printed as a warning), or None."""
        free, procs, config = self.health()
        base_free, base_procs, base_config = self.baseline
        why = None
        if procs > base_procs:
            ps, _ = self.run("ps")
            left = [l for l in ps[1:] if not re.search(r"\b(init|sh|ps)\s*$", l)]
            why = f"{name} left processes: " + "; ".join(l.strip() for l in left)
        elif base_free - free > RAM_DROP:
            why = f"{name}: internal RAM free dropped {(base_free - free) // 1024} KB"
        elif config != base_config:
            diff = [l for l in config if l not in base_config] or ["(a line is gone)"]
            why = f"{name} changed settings: " + "; ".join(diff)
        if why:
            self.warnings.append(why)
        return why

    def apply_gpu_clock(self):
        """--gpu-clock: set the card link's SPI clock through kshell after a boot (test
        mode ignores the card's system.conf, so gpu.clock_khz cannot do it)."""
        if self.gpu_clock:
            self.send_kshell(["kshell", f"gpu clock {self.gpu_clock}", "exit"])
            self.sync()

    def sync_tests(self):
        """Unpack /sys/tests.tgz to /sd/tests when the card's copy of the archive is
        missing or differs from the firmware's (16.59). The archive is copied last,
        so a failed unpack is redone next time."""
        _, status = self.run("cmp /sys/tests.tgz /sd/tests.tgz > /dev/null", timeout=120)
        if status == 0:
            return
        print("unpacking /sys/tests.tgz to /sd/tests", flush=True)
        self.run("rm -r /sd/tests /sd/tests.tgz", timeout=60)
        out, status = self.run("tar -xzf /sys/tests.tgz -C /sd", timeout=180)
        if status == 0:
            out, status = self.run("cp /sys/tests.tgz /sd/tests.tgz", timeout=30)
        if status != 0:
            raise TestFailure(f"can't unpack /sys/tests.tgz to /sd (is the SD card in?): {out}")

    def wait_boot(self):
        """Wait for the boot the UART's opening started, without typing anything."""
        self.after_boot(0, sync=False)

    def after_boot(self, since, sync=True):
        m = self.wait_for(r"ESP-ROM:.*?boot:(0x[0-9a-f]+)", 10, start=since, flags=re.S)
        if m.group(1) == "0x23" or "DOWNLOAD" in self.uart.text(since)[:400]:
            sys.exit("run.py: the board booted into download mode (GPIO0 held low); press RESET and check the UART port")
        self.boot_at = since + m.end()   # after this boot's ROM banner
        # Not anchored at the end: stray input at boot may follow the prompt.
        m = self.wait_for(r"\$ |Date \(YYYY-MM-DD\): ", 30, start=self.boot_at)
        if m.group(0).startswith("Date"):
            # The clock module asks when the DS1307 reads as never set.
            self.warnings.append("a boot asked for the date (the DS1307 read as not set); left it as it was")
            self.send("\r")
            self.wait_for(r"\$ ", 30, start=self.boot_at + m.end())
        self.quiet(0.5)
        if sync:
            self.sync()

    def sync(self):
        """Make sure sh is at a prompt and answers.

        Ctrl-U first drops anything half-typed. At boot that can be stray input:
        while the runner reopens the debug USB port (it reappears on every reset)
        the host's tty echoes a few bytes of the boot log back, and the firmware
        feeds debug-USB input to tty0 (CONFIG_TTY_USB_INPUT)."""
        for attempt in range(2):
            self.send("\x15")
            try:
                out, status = self.run("echo ready", timeout=10)
                if out[-1:] == ["ready"] and status == 0:
                    return
            except TestFailure:
                if attempt:
                    raise
                self.quiet(0.5)
        raise TestFailure(f"sh doesn't answer: {out!r} {status}")

    # --- commands ---------------------------------------------------------

    def enter(self, line):
        """Type `line` at sh's prompt, check sh's echo of it, then press Enter.

        The UART link now and then garbles a received byte, far more often
        with Wi-Fi on (README "Typing"), and a
        garbled command would run with the wrong text. So the line is typed
        without Enter; if the editor's echo differs, it is cleared and typed
        again. Enter itself is checked by its echo (a new line). Returns the
        UART offset where the accepted line's typing began."""
        if "\n" in line or "\r" in line:
            raise ValueError("one line per command")
        checked = len(line.encode()) <= SH_EDIT_MAX
        t0, retyped0 = time.monotonic(), self.retyped
        try:
            return self._type_line(line, checked)
        finally:
            self.type_seconds = time.monotonic() - t0
            self.type_retypes = self.retyped - retyped0

    def _type_line(self, line, checked):
        for attempt in range(TYPE_TRIES):
            if attempt:
                self.retyped += 1
                self.uart.mark(f"echo garbled, typing the line again ({attempt + 1})")
                self.clear_line()
            start = self.uart.size()
            self.send(line)
            if checked and not self.echoed(line, start):
                continue
            echo_end = self.uart.size()
            self.send("\r")
            if not checked or self.newline_echoed(echo_end):
                return start
        raise TestFailure(f"sh's echo of the typed line was wrong {TYPE_TRIES} times: {line!r}")

    def echoed(self, line, start, still=0.2):
        """True once the UART text after `start` (cleaned) ends with `line`;
        False when it stays different for `still` seconds."""
        size = len(line.encode())
        end = time.monotonic() + 3 + size / 1000
        last, quiet_since = -1, time.monotonic()
        while time.monotonic() < end:
            now = self.uart.size()
            if clean(self.uart.text(start)).endswith(line):
                return True
            if now != last:
                last, quiet_since = now, time.monotonic()
            elif now - start >= size and time.monotonic() - quiet_since >= still:
                return False
            self.check_alive(start)
            time.sleep(0.01)
        return False

    def newline_echoed(self, start):
        """True if sh echoed Enter (a new line) after `start`."""
        try:
            self.wait_for(r"\n", 2, start=start)
            return True
        except TestFailure:
            return False

    def clear_line(self):
        """Empty sh's line editor, whatever a garbled byte left it in: an
        escape sequence's final byte ends a half-read one (ESC [ 0 m does
        nothing otherwise), then Ctrl-U erases the line."""
        start = self.uart.size()
        self.send("\x1b[0m\x15")
        try:
            self.wait_for(r"\$ (\x1b\[K)?$", 2, start=start)
        except TestFailure:
            pass
        self.quiet(0.1)

    def run(self, command, timeout=10):
        """Type `command` at sh's prompt; return (output lines, exit status)."""
        # A line ending in `&` already ends its pipeline; `; ` after it is a syntax error.
        sep = " " if command.rstrip().endswith("&") else "; "
        t = {}
        try:
            start = self.enter(f"{START_TYPED}; {command}{sep}{END_TYPED}")
            t["entered"] = time.monotonic()
            try:
                begin = self.wait_for(START_SEEN + r"\r?\n", 5, start=start)
                end = self.wait_for(END_SEEN + r"(\d+)\r?\n", timeout, start=start + begin.end())
            except TestFailure:
                self.interrupt()
                raise
            t["ended"] = time.monotonic()
            text = self.uart.text(start)
            body = text[begin.end():begin.end() + end.start()]
            status = int(end.group(1))
            self.wait_for(r"\$ (\x1b\[K)?$", 5, start=start + begin.end() + end.end())
        finally:
            self.record(command, t)
        lines = clean(body).split("\n")
        if lines and lines[-1] == "":
            lines.pop()
        return lines, status

    def record(self, command, t):
        """Append the timing record of the command just run: `t` holds the monotonic
        times reached ("entered", "ended"); a missing one means the command failed
        before it, and the phase is cut at now."""
        now = time.monotonic()
        entered = t.get("entered")
        typing = self.type_seconds
        if entered is None:
            entered = now
        ended = t.get("ended", now)
        self.records.append({
            "file": self.cur_file, "line": self.cur_line, "phase": self.phase,
            "type": typing, "run": ended - entered, "prompt": now - ended,
            "retypes": self.type_retypes, "command": command})

    def run_raw(self, line, timeout=10):
        """Type `line` as it is (no markers), for lines sh refuses to parse;
        return (output lines up to the next prompt, sh's $? afterwards)."""
        t = {}
        try:
            start = self.enter(line)
            t["entered"] = time.monotonic()
            echo = self.wait_for(r"\r\n", 5, start=start)
            after = start + echo.end()
            prompt = self.wait_for(r"\r[^\r\n]*\$ (\x1b\[K)?$", timeout, start=after)
            t["ended"] = time.monotonic()
        finally:
            self.record(line, t)
        body = self.uart.text(after)[:prompt.start()]
        lines = clean(body).split("\n")
        if lines and lines[-1] == "":
            lines.pop()
        return lines, self.last_status()

    def last_status(self):
        """sh's $? (the status of the line typed before)."""
        start = self.enter(END_TYPED)
        end = self.wait_for(END_SEEN + r"(\d+)\r?\n", 5, start=start)
        self.wait_for(r"\$ (\x1b\[K)?$", 5, start=start + end.end())
        return int(end.group(1))

    def interrupt(self):
        """After a timeout: Ctrl-C until sh shows a prompt again."""
        for _ in range(3):
            start = self.uart.size()
            self.send("\x03")
            try:
                self.wait_for(r"\$ (\x1b\[K)?$", 3, start=start)
                self.quiet(0.3)
                return
            except TestFailure:
                pass
        raise BoardCrash("sh doesn't come back after Ctrl-C")

    def output_since(self, start):
        return clean(self.uart.text(start))

    # --- per-file setup ---------------------------------------------------

    def setup(self):
        """A clean scratch directory on the card, as the current directory."""
        out, status = self.run(f"rm -r {WORKDIR}; mkdir {os.path.dirname(WORKDIR)}; mkdir {WORKDIR}; cd {WORKDIR}; pwd", timeout=30)
        if status != 0 or out[-1:] != [WORKDIR]:
            raise TestFailure(f"can't make {WORKDIR} (is the SD card in?): {out}")
        if self.card is None:
            self.card = self.card_alive()

    def card_alive(self):
        """True if the graphics card answered the boot's size request (winsize
        shows a size other than 24x80, which stays when nobody answers)."""
        out, _ = self.run("/sd/tests/winsize")
        m = re.match(r"(\d+) rows, (\d+) columns", out[0] if out else "")
        winsize = (int(m.group(1)), int(m.group(2))) if m else None
        alive = winsize is not None and winsize != (24, 80)
        if alive:
            self.winsize = winsize
        return alive

    def close(self):
        self.uart.closing = self.debug.closing = True

    # --- test mode (kernel flag, kshell `testmode`, task 16.43) -----------

    def test_mode_shown(self):
        """True if the last boot printed the test mode line on the UART."""
        return "Test mode is on:" in self.uart.text(self.boot_at)

    def send_kshell(self, commands):
        """Type kshell commands on the debug USB port (its input feeds tty0). Nothing
        is read back: that log loses bytes; the proof is the next boot's UART line."""
        for cmd in commands:
            self.debug.write((cmd + "\r").encode())
            time.sleep(1)

    def set_test_mode(self, on):
        """Set the flag through kshell and prove it on the UART boot line (16.55). In
        test mode the card's /sd/etc/system.conf is ignored and never written (settings
        live in RAM, session = sh, no services), so every run sees the same settings
        and leaves the card as it was. Ends on a fresh boot at sh's prompt."""
        if self.test_mode_shown() == on:
            return
        word = "on" if on else "off"
        for attempt in range(1, 4):
            self.send_kshell(["kshell", f"testmode {word}", "exit"])
            self.reset(sync=False)
            if self.test_mode_shown() == on:
                print(f"run.py: test mode {word} (try {attempt})", flush=True)
                return
        boot = clean(self.uart.text(self.boot_at))[-300:]
        raise TestFailure(f"can't turn test mode {word} (kshell over the debug USB port); the last boot showed:\n{boot}")


# --- transcripts -------------------------------------------------------------

class Case:
    def __init__(self, file, line, command, timeout):
        self.file, self.line, self.command, self.timeout = file, line, command, timeout
        self.raw = False      # `$! line`: typed as it is, see Board.run_raw
        self.expect = []      # expected lines (see match_lines)
        self.status = 0       # expected exit status; None: any

    @property
    def name(self):
        return f"{os.path.basename(self.file)}:{self.line}: $ {self.command}"


def parse_transcript(path):
    """Return (file directives, cases)."""
    directives, cases = set(), []
    timeout = 10
    case = None
    with open(path, encoding="utf-8") as f:
        for number, raw in enumerate(f, 1):
            line = raw.rstrip("\n")
            if line.startswith("$ ") or line.startswith("$! "):
                raw_line = line.startswith("$! ")
                case = Case(path, number, line[3:] if raw_line else line[2:], timeout)
                case.raw = raw_line
                cases.append(case)
            elif line.startswith("#"):
                case = None
            elif line.startswith("% "):
                words = line[2:].split()
                if words[0] == "timeout":
                    timeout = float(words[1])
                else:
                    directives.add(" ".join(words))
                case = None
            elif case is None:
                if line.strip():
                    raise SystemExit(f"{path}:{number}: text outside a test: {line!r}")
            elif line.startswith("? "):
                value = line[2:].strip()
                case.status = None if value == "*" else int(value)
            else:
                case.expect.append(line)
    for c in cases:
        while c.expect and c.expect[-1] == "":
            c.expect.pop()
    return directives, cases


def match_lines(expect, got):
    """Expected lines against output lines. An expected line is literal text, or
    `~ REGEX` (the whole line matches), or `...` (any number of lines); a
    leading backslash makes the rest literal."""
    def m(i, j):
        if i == len(expect):
            return j == len(got)
        e = expect[i]
        if e == "...":
            return any(m(i + 1, k) for k in range(j, len(got) + 1))
        if j == len(got):
            return False
        if e.startswith("~ "):
            try:
                ok = re.fullmatch(e[2:], got[j]) is not None
            except re.error as err:
                raise TestFailure(f"bad regex {e[2:]!r}: {err}")
        else:
            ok = (e[1:] if e.startswith("\\") else e) == got[j]
        return ok and m(i + 1, j + 1)
    return m(0, 0)


def run_case(board, case):
    run = board.run_raw if case.raw else board.run
    board.cur_line = case.line
    try:
        got, status = run(case.command, timeout=case.timeout)
    finally:
        board.cur_line = None
    problems = []
    if not match_lines(case.expect, got):
        problems.append("expected:\n" + "\n".join("    " + l for l in case.expect)
                        + "\n  got:\n" + "\n".join("    " + l for l in got))
    if case.status is not None and status != case.status:
        problems.append(f"exit status {status}, expected {case.status}"
                        + ("" if problems else "\n  output:\n" + "\n".join("    " + l for l in got)))
    if problems:
        raise TestFailure("\n  ".join(problems))


# --- runner ------------------------------------------------------------------

class Results:
    def __init__(self, verbose):
        self.verbose = verbose
        self.passed = self.failed = self.skipped = 0
        self.failures = []
        self.kinds = {"timeout": 0, "mismatch": 0, "crash": 0}
        self.file_times = []   # (seconds, file name)

    def ok(self, name):
        self.passed += 1
        if self.verbose:
            print(f"  ok    {name}")

    def fail(self, name, why):
        self.failed += 1
        self.failures.append(name)
        kind = "timeout" if isinstance(why, Timeout) else "crash" if isinstance(why, BoardCrash) else "mismatch"
        self.kinds[kind] += 1
        print(f"  FAIL  {name} [{kind}]\n  {why}")

    def skip(self, name, why):
        self.skipped += 1
        print(f"  skip  {name}: {why}")


def requirements_unmet(board, directives, args):
    if "destructive" in directives and not args.destructive:
        return "destructive (run with --destructive)"
    if "needs card" in directives and not board.card:
        if board.card_lost:
            return f"card lost after {board.card_lost}"
        return "needs the graphics card (none answered)"
    return None


def run_file(board, path, args, results):
    """Run one file; print its name first (a hang shows where), then its time."""
    name = os.path.basename(path)
    print(f"{name}", flush=True)
    started = time.monotonic()
    failed_before = results.failed
    try:
        ran = run_file_body(board, path, name, args, results)
        if ran and board.file_needs_card and results.failed > failed_before:
            check_card(board, name)
        if ran and not board.dirty:
            if results.failed > failed_before:
                board.dirty = f"{name} had failures"
            elif not board.crashed:
                try:
                    board.dirty = board.check_health(name)
                except (TestFailure, BoardCrash) as e:
                    board.warnings.append(f"{name}: health check failed: {e}")
                    board.dirty = "health check failed"
    finally:
        seconds = time.monotonic() - started
        results.file_times.append((seconds, name))
        print(f"  ({seconds:.0f} s)")


def check_card(board, name):
    """After a card file failed: if the card no longer answers, reset once and
    ask again; still silent, drop the card files from the run (16.65c)."""
    try:
        if board.card_alive():
            return
        board.crashed = False
        board.reset()
        if board.card_alive():
            board.dirty = None
            return
    except (TestFailure, BoardCrash) as e:
        board.warnings.append(f"{name}: card check failed: {e}")
    board.card_lost = name
    board.card = False
    board.dirty = "card lost"
    print(f"  graphics card lost after {name}: the other card files are skipped")


def run_file_body(board, path, name, args, results):
    if path.endswith(".t"):
        directives, cases = parse_transcript(path)
        tests = [(case.name, lambda b, case=case: run_case(b, case)) for case in cases]
    else:
        module = load_module(path)
        directives = set(getattr(module, "DIRECTIVES", []))
        found = [(n, f) for n, f in vars(module).items() if n.startswith("test_") and callable(f)]
        found.sort(key=lambda t: t[1].__code__.co_firstlineno)
        tests = [(f"{name}: {n}", f) for n, f in found]
    board.file_needs_card = "needs card" in directives
    try:
        # Reset when the board is not known to be clean (16.65b); never with
        # --no-reset (a crash still resets), never right after a boot.
        wanted = board.crashed or (not args.no_reset and not board.fresh and (
            board.dirty or args.reset_each or "reboot" in directives))
        if wanted:
            board.crashed = False
            board.reset()
        board.dirty = None
        board.setup()
    except (TestFailure, BoardCrash) as e:
        results.fail(f"{name}: setup", e)
        board.dirty = "setup failed"
        return False
    board.fresh = False
    why = requirements_unmet(board, directives, args)
    if why:
        results.skip(name, why)
        return False
    board.cur_file, board.phase = name, "test"
    mark, loop_start = len(board.records), time.monotonic()
    try:
        return run_tests(board, name, tests, results)
    finally:
        board.cur_file, board.phase = "(runner)", "setup"
        if path.endswith(".py"):
            inside = sum(r["type"] + r["run"] + r["prompt"] for r in board.records[mark:])
            board.py_outside += max(0.0, time.monotonic() - loop_start - inside)


def run_tests(board, name, tests, results):
    for i, (test_name, func) in enumerate(tests):
        try:
            board.check_alive()
            func(board)
            results.ok(test_name)
            continue
        except Skip as e:
            results.skip(test_name, e)
            continue
        except (TestFailure, AssertionError, BoardCrash) as e:
            results.fail(test_name, e)
        try:
            recover(board)
        except (TestFailure, BoardCrash) as e:
            results.fail(f"{name}: recovery after {test_name}", e)
            for rest, _ in tests[i + 1:]:
                results.skip(rest, "not run: the board doesn't recover")
            board.crashed = True
            return True
    return True


def recover(board):
    """Back to sh's prompt in the scratch directory after a failed test: a reset
    if the board rebooted (the directory is kept), else Ctrl-C."""
    if board.crashed:
        board.crashed = False
        board.reset()
    else:
        board.interrupt()
        board.sync()
    board.run(f"cd {WORKDIR}")


def load_module(path):
    spec = importlib.util.spec_from_file_location(os.path.splitext(os.path.basename(path))[0], path)
    module = importlib.util.module_from_spec(spec)
    # Test files `from run import ...`: give them this module, not a second copy
    # (whose exception classes the runner wouldn't catch).
    sys.modules.setdefault("run", sys.modules[__name__])
    spec.loader.exec_module(module)
    return module


def find_files(names):
    every = sorted(glob.glob(os.path.join(HERE, "*.t")) + glob.glob(os.path.join(HERE, "test_*.py")))
    if not names:
        return every
    chosen = []
    for n in names:
        hits = [p for p in every if os.path.basename(p) in (n, n + ".t", "test_" + n + ".py", n + ".py")]
        if not hits:
            sys.exit(f"run.py: no test file named {n!r}")
        chosen += hits
    return chosen


STILL_ON = "TEST MODE IS STILL ON: run 'make board-test-off' (kernel/) when the debug USB port is back"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("files", nargs="*")
    parser.add_argument("--destructive", action="store_true")
    parser.add_argument("--cmd")
    parser.add_argument("--probe", action="store_true")
    parser.add_argument("--test-mode-off", action="store_true")
    parser.add_argument("--gpu-clock", type=int)
    parser.add_argument("--no-reset", action="store_true")
    parser.add_argument("--reset-each", action="store_true")
    parser.add_argument("--uart", default="/dev/serial/by-id/usb-1a86_*")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    if args.test_mode_off:
        board = Board(args.uart, OUT)   # opening the UART resets the board
        try:
            board.wait_boot()
            board.set_test_mode(False)   # nothing to do if the boot shows it off
        except TestFailure as e:
            sys.exit(f"run.py: {e}\n{STILL_ON}")
        finally:
            board.close()
        return 0

    files = [] if args.cmd or args.probe else find_files(args.files)
    # A SIGTERM (a timeout, Ctrl-C of make, a closed terminal) must run the
    # `finally` below, or the board stays in test mode (it is kept in NVS).
    def interrupt(signum, frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, interrupt)
    signal.signal(signal.SIGHUP, interrupt)
    board = Board(args.uart, OUT)   # opening the UART resets the board
    try:
        board.wait_boot()
        board.set_test_mode(True)       # ends on a fresh boot in test mode
        return run_battery(board, args, files)
    finally:
        # Ignore further signals: the cleanup must finish.
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        signal.signal(signal.SIGHUP, signal.SIG_IGN)
        try:
            board.set_test_mode(False)
        except TestFailure as e:
            print(f"run.py: {e}", file=sys.stderr)
            print(STILL_ON, file=sys.stderr)
        board.close()


PROBES = [   # (label, command, raw): what to time with --probe
    ("pwd (raw, no markers)", "pwd", True),
    ("pwd (builtin)", "pwd", False),
    ("true (smallest ELF)", "true", False),
    ("echo x", "echo x", False),
    ("lua -e ''", "lua -e ''", False),
    ("bt.lua wait-file", "lua /sd/tests/bt.lua wait-file /sd/tests/bt.lua", False),
    ("git (usage text)", "git", False),
    ("cat small file", "cat /sd/tests/bt.lua > /dev/null", False),
]
PROBE_RUNS = 20


def probe(board):
    """--probe: time how long common commands take; print the run phase's median
    and max, then the estimated cost of the markers and of starting an ELF."""
    import statistics
    med = {}
    print(f"{'command':<26} {'n':>3} {'median':>8} {'max':>8}  (run phase, ms)")
    board.cur_file, board.phase = "(probe)", "test"
    for label, command, raw in PROBES:
        runs, statuses = [], []
        for _ in range(PROBE_RUNS):
            _, status = (board.run_raw if raw else board.run)(command)
            statuses.append(status)
            r = board.records[-1]
            runs.append((r["run"] + (0 if raw else r["prompt"])) * 1000)
        med[label] = statistics.median(runs)
        bad = sorted(set(statuses) - {0})
        note = f"  (exit {bad} in {sum(1 for x in statuses if x)} runs)" if bad else ""
        print(f"{label:<26} {len(runs):>3} {med[label]:>8.0f} {max(runs):>8.0f}{note}")
    markers = med["pwd (builtin)"] - med["pwd (raw, no markers)"]
    start = med["true (smallest ELF)"] - med["pwd (builtin)"]
    print(f"two marker echos per command: ~{markers:.0f} ms (pwd with markers - pwd raw)")
    print(f"starting one small ELF:       ~{start:.0f} ms (true - pwd, both with markers)")
    board.cur_file, board.phase = "(runner)", "setup"
    return 0


def run_battery(board, args, files):
    wall_start = time.monotonic()   # for the time: block; includes the sync below
    board.sync()
    board.gpu_clock = args.gpu_clock
    board.apply_gpu_clock()
    try:
        board.sync_tests()
    except TestFailure as e:
        print(f"run.py: {e}", file=sys.stderr)
        return 1
    if args.cmd:
        out, status = board.run(args.cmd, timeout=60)
        print("\n".join(out))
        print(f"[exit {status}]")
        return 0

    if args.probe:
        return probe(board)

    results = Results(args.verbose)
    started = time.monotonic()
    board.baseline = board.health()
    board.fresh = True
    try:
        for path in files:
            run_file(board, path, args, results)
    finally:
        # Also on Ctrl-C or a crash: the records so far are what one wants then.
        timing.write_tsv(os.path.join(OUT, "timing.tsv"), board.records)

    if board.retyped:
        board.warnings.append(f"{board.retyped} typed lines came back garbled and were typed again")
    for w in board.warnings:
        print(f"warning: {w}")
    print(f"boots: {board.boots}, {board.boot_seconds:.0f} s booting")
    slow = sorted(results.file_times, reverse=True)[:5]
    print("slowest: " + ", ".join(f"{n} {t:.0f} s" for t, n in slow))
    print("\n".join(timing.summary(board.records, time.monotonic() - wall_start,
                                 board.boot_seconds, board.py_outside)))
    if results.failed:
        print("failures: " + ", ".join(f"{c} {k}" for k, c in results.kinds.items() if c))
    card = (f"graphics card: lost after {board.card_lost}" if board.card_lost else
            f"graphics card: {'yes, ' + 'x'.join(map(str, board.winsize)) if board.card else 'no'}")
    print(f"\n{results.passed} passed, {results.failed} failed, {results.skipped} skipped"
          f" in {time.monotonic() - started:.0f} s ({card}; logs in {os.path.relpath(OUT)})")
    return 1 if results.failed else 0


if __name__ == "__main__":
    sys.exit(main())
