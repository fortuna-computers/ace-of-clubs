"""cpm (14.26b): RunCPM in the terminal: CCP prompt, DIR, MBASIC, drive B: on the SD,
the read-only drive A: (the ROM disk's /sys/cpm/A), EXIT and the terminal afterwards."""

import re
import time

from run import TestFailure

MBASIC_SIZE = 24320
PROMPT = r"\$ (\x1b\[K)?$"


def guarded(test):
    """On a failure leave cpm with Ctrl-], so the runner's Ctrl-C finds sh again."""
    def run(b):
        try:
            test(b)
        except BaseException:
            b.send("\x1d")
            time.sleep(1)
            raise
    run.__name__ = test.__name__
    run.__doc__ = test.__doc__
    return run


def start_cpm(b):
    """Run cpm at sh's prompt; return the UART offset where it began."""
    b.run("rm -rf /sd/cpm/B")
    start = b.uart.size()
    b.send("cpm\r")
    b.wait_for(r"A0>", 20, start=start)
    return start


def cpm(b, text, expect, start, timeout=15):
    """Type `text` (ends with CR) at CP/M and wait for regex `expect` after it."""
    at = b.uart.size()
    b.send(text)
    b.wait_for(expect, timeout, start=at)
    return b.uart.text(at)


def leave(b, start):
    b.send("EXIT\r")
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)


@guarded
def test_prompt_dir_and_exit(b):
    start = start_cpm(b)
    shown = cpm(b, "DIR\r", r"MBASIC\s+COM", start)
    assert "EXIT" in shown, shown
    leave(b, start)
    out, status = b.run("echo ok")
    assert out == ["ok"] and status == 0, (out, status)


@guarded
def test_mbasic_and_drive_b(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    cpm(b, "PRINT 2+3\r", r"\b5\b", start)
    cpm(b, '10 PRINT "HI"\r', r'PRINT "HI"\s*\n', start)   # a program line gets no Ok
    cpm(b, 'SAVE "B:T.BAS",A\r', r"Ok", start)
    cpm(b, "SYSTEM\r", r"A0>", start)
    cpm(b, "B:\r", r"B0>", start)
    cpm(b, "DIR\r", r"T\s+BAS", start)
    leave(b, start)
    out, status = b.run("ls /sd/cpm/B/0")
    assert out == ["T.BAS"] and status == 0, (out, status)


@guarded
def test_backspace_erases_in_mbasic(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    b.send("PRINT 1X")
    b.send("\x7f")                      # what term's Backspace sends
    cpm(b, "2\r", r"\b12\b", start)   # PRINT 1X would end in a Syntax error
    cpm(b, "SYSTEM\r", r"A0>", start)
    leave(b, start)


@guarded
def test_drive_a_is_read_only(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    cpm(b, '10 PRINT "X"\r', r'PRINT "X"\s*\n', start)
    cpm(b, 'SAVE "A:W.BAS",A\r', r"R/O", start)
    b.send("x")                      # the BDOS error waits for a key, then restarts CP/M
    b.wait_for(r"A0>", 10, start=start + 20)
    out = cpm(b, "DIR\r", r"MBASIC\s+COM", start)
    assert "W" not in re.findall(r"\bW\s+BAS", out), out
    leave(b, start)
    out, status = b.run("ls /sys/cpm/A/0")
    assert "W.BAS" not in out, out


@guarded
def test_rom_drive_is_the_same_files(b):
    start = start_cpm(b)
    cpm(b, "DIR\r", r"ZORK1\s+COM", start)
    leave(b, start)
    out, status = b.run("ls /sys/cpm/A/0")
    assert "ZORK1.COM" in out and "WS.COM" in out, out
    out, status = b.run("wc -c < /sys/cpm/A/0/MBASIC.COM")
    assert out == [str(MBASIC_SIZE)], out


@guarded
def test_zork_starts_and_quits(b):
    start = start_cpm(b)
    cpm(b, "ZORK1\r", r"West of House", start, timeout=40)
    cpm(b, "QUIT\r", r"affirmative", start)
    cpm(b, "Y\r", r"A0>", start, timeout=20)
    leave(b, start)


@guarded
def test_ctrl_c_is_cpms_and_ctrl_close_bracket_leaves(b):
    start = start_cpm(b)
    cpm(b, "\x03", r"A0>", start)       # ^C at the prompt is a warm boot, not a kill
    cpm(b, "DIR\r", r"MBASIC\s+COM", start)
    b.send("\x1d")                      # Ctrl-]: out at once
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)
    out, status = b.run("echo ok")
    assert out == ["ok"] and status == 0, (out, status)

