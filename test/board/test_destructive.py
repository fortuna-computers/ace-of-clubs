"""Tests that change the machine: eject and remount the card (and rewrite its
last sector with its own bytes), set the clock (put back from the PC's time),
reboot and halt, and the second-partition ones (only if /sd2 has a BOARD-TEST-SCRATCH file).
Run only with --destructive."""

import calendar
import re
import time

from run import Skip, TestFailure, clean

DIRECTIVES = ["destructive"]


def test_acetest_eject(b):
    b.run("cd /")
    out, status = b.run("/sys/tests/acetest eject", timeout=120)
    b.run("cd /sd/tmp/bt")
    assert re.fullmatch(r"acetest: \d+ passed, 0 failed", out[-1]), "\n".join(out)
    assert status == 0


def test_set_the_clock_and_put_it_back(b):
    out, _ = b.run("date +%Z")
    if out != ["UTC"]:
        raise Skip(f"board time zone {out}: can't put the PC's time back")
    try:
        out, status = b.run("date 010112002030")
        assert status == 0, out
        out, _ = b.run("date +%Y%m%d%H%M")
        assert out == ["203001011200"], out
    finally:
        # Put the PC's UTC time back (to the minute: sbase date takes no seconds).
        now = time.gmtime(time.time() + 30)
        b.run(time.strftime("date %m%d%H%M%Y", now))
    out, _ = b.run("date +%s")
    drift = abs(int(out[0]) - calendar.timegm(time.gmtime()))
    assert drift < 120, f"clock put back {drift} s off"


def scratch_partition(b):
    out, status = b.run("ls /sd2/BOARD-TEST-SCRATCH")
    if status != 0:
        raise Skip("no /sd2/BOARD-TEST-SCRATCH (put that file on a spare partition to allow these)")


def test_mv_across_volumes(b):
    scratch_partition(b)
    b.run("mkdir mvd; seq 1 1000 > mvd/n; echo x > mvd/x")
    out, status = b.run("mv mvd /sd2/mvd; ls /sd2/mvd; wc -l < /sd2/mvd/n; ls mvd")
    b.run("rm -r /sd2/mvd")
    assert out[:3] == ["n", "x"] + out[2:3] and "1000" in out[2] and "No such file" in out[3], out


def test_reboot_keeps_a_file_and_boots_again(b):
    """reboot (task 9.1.2): /sd is unmounted cleanly, the board boots to sh."""
    b.run("echo kept-across-reboot > reboot.txt")
    before = b.uart.size()
    b.enter("reboot")   # no prompt comes back: the board restarts
    b.after_boot(before)
    b.sync()
    out, status = b.run("cat /sd/tmp/bt/reboot.txt; rm /sd/tmp/bt/reboot.txt")
    b.run("cd /sd/tmp/bt")
    assert out == ["kept-across-reboot"] and status == 0, out


def test_halt_says_power_off_then_reset_boots(b):
    """halt (task 9.1.2): the message, no prompt; a reset boots again."""
    start = b.enter("halt")
    b.wait_for(r"You can turn off the power now\.", 15, start=start)
    time.sleep(2)
    after = b.uart.text(start)
    tail = after[after.index("You can turn off"):]
    assert "$ " not in tail, f"a prompt came back after halt: {clean(tail)!r}"
    b.reset()
    b.sync()
    b.run("cd /sd/tmp/bt")
