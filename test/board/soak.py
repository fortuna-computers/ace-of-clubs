#!/usr/bin/env python3
"""Soak: loop scenarios on the board and watch the internal heap (task 16.52).

    test/board/soak.py [options] [SCENARIO...]

Each scenario runs ROUNDS rounds of a few shell commands; `memwatch` (one line) is read
before the first round, after round 1 (the baseline: caches and pools fill once) and after
the last. A scenario passes if the internal `free` after the last round is within TOL bytes
of the baseline and `largest` has not shrunk by more than TOL. The table shows the drift
per round, so a slow leak shows even under the tolerance.

Options:
    --rounds N      rounds per scenario (default: each scenario's own)
    --tol BYTES     allowed drift in bytes (default 2048; see --calibrate)
    --calibrate     no scenario: sample memwatch every few seconds on an idle board and
                    print the noise (min, max, spread), to choose --tol
    --list          list the scenarios and exit
    --uart PORT     UART port (default: the CH340)

Not part of the battery (it takes minutes to hours). The GUI scenarios (window programs
opened and closed) need a shell way to start a window program and close its window; there
is none yet, so they are not here (the plan's step 4: gui). Needs what run.py needs.
"""

import argparse
import re
import signal
import sys
import time

import run
from run import TestFailure

MEMWATCH = re.compile(r"internal free=(\d+) largest=(\d+) min=(\d+) total=(\d+) psram free=(\d+)")

# name: (rounds, setup commands, round commands, cleanup commands). Every command must exit 0.
# Loopback only, so no Wi-Fi or PC is needed (except `net`, which skips what fails offline).
SCENARIOS = {
    "spawn": (200, [], [
        "/sd/tests/hello > /dev/null",
        "echo a | cat | cat > /dev/null",
        "/sd/tests/crash > /dev/null 2>&1; true",
    ], []),
    "files": (30, ["rm -rf /sd/tmp/soak; mkdir -p /sd/tmp/soak /tmp/soak"], [
        "echo data > /sd/tmp/soak/f; cat /sd/tmp/soak/f > /dev/null; rm /sd/tmp/soak/f",
        "echo data > /tmp/soak/f; cat /tmp/soak/f > /dev/null; rm /tmp/soak/f",
        "ls -l /sd/tests > /dev/null",
    ], ["rm -rf /sd/tmp/soak /tmp/soak"]),
    "fetch": (50, ["mkdir -p /sd/tmp/soak; echo ok > /sd/tmp/soak/R"], [
        "nc -l 8080 < /sd/tmp/soak/R > /dev/null & sleep 1; fetch -s -o /sd/tmp/soak/F http://127.0.0.1:8080/x; true",
        "fetch -s http://127.0.0.1:1/x > /dev/null 2>&1; true",
        "fetch -s http://no-such-host.invalid/ > /dev/null 2>&1; true",
    ], ["rm -rf /sd/tmp/soak"]),
    "sockets": (50, ["mkdir -p /sd/tmp/soak; echo hi > /sd/tmp/soak/R"], [
        "nc -l 8081 < /sd/tmp/soak/R > /dev/null & sleep 1; nc 127.0.0.1 8081 < /sd/tmp/soak/R > /dev/null; wait",
    ], ["rm -rf /sd/tmp/soak"]),
    "net": (10, [], [
        "ping -c 1 127.0.0.1 > /dev/null; true",
        "host localhost > /dev/null 2>&1; true",
    ], []),
    "threads": (20, [], [
        "/sd/tests/threadtest > /dev/null 2>&1; true",
        "/sd/tests/mqtest > /dev/null 2>&1; true",
        "/sd/tests/pipetest > /dev/null 2>&1; true",
    ], []),
    "images": (30, [], [
        "/sd/tests/imgsmoke /sd/tests/img.png > /dev/null 2>&1; true",
        "/sd/tests/imgsmoke /sd/tests/img.jpg > /dev/null 2>&1; true",
        "/sd/tests/imgsmoke /sd/tests/img.gif > /dev/null 2>&1; true",
    ], []),
}


def sample(b):
    """(free, largest, min, total, psram_free) of the internal heap, from memwatch."""
    out, status = b.run("/sys/sh/memwatch", timeout=20)
    for line in out:
        m = MEMWATCH.search(line)
        if m:
            return tuple(int(x) for x in m.groups())
    raise TestFailure(f"memwatch: no heap line (status {status}): {out}")


def calibrate(b, samples=30, gap=5):
    print(f"calibrating: {samples} samples, {gap} s apart, nothing running")
    free, largest = [], []
    for _ in range(samples):
        s = sample(b)
        free.append(s[0])
        largest.append(s[1])
        time.sleep(gap)
    for name, v in (("free", free), ("largest", largest)):
        print(f"  {name}: min {min(v)} max {max(v)} spread {max(v) - min(v)} bytes")
    print(f"suggested --tol: {2 * max(max(free) - min(free), max(largest) - min(largest))} bytes at least")


def run_scenario(b, name, rounds, tol):
    _, setup, cmds, cleanup = SCENARIOS[name]
    for c in setup:
        b.run(c, timeout=60)
    try:
        before = sample(b)
        for r in range(rounds):
            for c in cmds:
                b.run(c, timeout=60)
            if r == 0:
                base = sample(b)
        last = sample(b)
    finally:
        for c in cleanup:
            b.run(c, timeout=60)
    n = max(rounds - 1, 1)
    d_free = last[0] - base[0]
    d_large = last[1] - base[1]
    ok = d_free >= -tol and d_large >= -tol
    return ok, base[0] - before[0], d_free, d_large, n, last


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("scenarios", nargs="*")
    ap.add_argument("--rounds", type=int)
    ap.add_argument("--tol", type=int, default=2048)
    ap.add_argument("--calibrate", action="store_true")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--uart", default="/dev/serial/by-id/usb-1a86_*")
    args = ap.parse_args()
    if args.list:
        for n, (r, _, cmds, _) in SCENARIOS.items():
            print(f"{n:<8} {r:>4} rounds, {len(cmds)} commands")
        return 0
    names = args.scenarios or list(SCENARIOS)
    bad = [n for n in names if n not in SCENARIOS]
    if bad:
        sys.exit(f"soak.py: unknown scenario {bad} (try --list)")

    def interrupt(signum, frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, interrupt)
    signal.signal(signal.SIGHUP, interrupt)
    b = None
    for attempt in range(3):   # opening the UART resets the board; the first boot is sometimes missed
        b = run.Board(args.uart, run.OUT)
        try:
            b.wait_boot()
            break
        except (TestFailure, run.BoardCrash) as e:
            print(f"soak.py: boot not seen (try {attempt + 1}): {str(e).splitlines()[0]}", file=sys.stderr)
            b.close()
            if attempt == 2:
                return 1
    failed = 0
    try:
        b.set_test_mode(True)
        b.sync()
        b.sync_tests()
        b.setup()
        if args.calibrate:
            calibrate(b)
            return 0
        print(f"{'scenario':<8} {'rounds':>6} {'start cost':>10} {'free drift':>10} {'/round':>7} {'largest drift':>13}  result")
        for name in names:
            rounds = args.rounds or SCENARIOS[name][0]
            try:
                ok, cost, df, dl, n, last = run_scenario(b, name, rounds, args.tol)
            except TestFailure as e:
                print(f"{name:<8} {rounds:>6}  ERROR {e}")
                failed += 1
                continue
            failed += not ok
            print(f"{name:<8} {rounds:>6} {cost:>10} {df:>10} {df / n:>7.1f} {dl:>13}  {'ok' if ok else 'DRIFT'}")
    finally:
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        signal.signal(signal.SIGHUP, signal.SIG_IGN)
        try:
            b.set_test_mode(False)
        except TestFailure as e:
            print(f"soak.py: {e}", file=sys.stderr)
            print(run.STILL_ON, file=sys.stderr)
        b.close()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
