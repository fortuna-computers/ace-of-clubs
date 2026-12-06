"""kshell, entered from sh's `kshell` built-in: inspection, files, programs,
the hidden TTY waiting, `exit` back to sh."""

import re
import time

from run import Skip, TestFailure, WORKDIR

KPROMPT = r"\r?\n?[^\r\n]*> $"


def enter(b):
    start = b.uart.size()
    b.send("kshell\r")
    b.wait_for(KPROMPT, 10, start=start + 8)
    b.quiet(0.3)
    return b.output_since(start)


def leave(b):
    b.send("exit\r")
    time.sleep(0.5)
    b.quiet(0.3)
    b.sync()


def k(b, command, timeout=10):
    """Run a kshell command; return its output lines."""
    start = b.uart.size()
    b.send(command + "\r")
    echo = b.wait_for(r"\r?\n", 5, start=start)
    after = start + echo.end()
    prompt = b.wait_for(KPROMPT, timeout, start=after)
    body = b.output_since(after)[:len(b.output_since(after)) - len(b.output_since(after + prompt.start()))]
    lines = body.split("\n")
    return [l for l in lines if l.strip()]


def test_enter_shows_the_banner_and_exit_returns_to_sh(b):
    seen = enter(b)
    assert "Ace of Clubs" in seen, seen
    leave(b)
    out, _ = b.run("pwd")
    assert out == [WORKDIR], out


def test_inspection_commands(b):
    enter(b)
    try:
        for command, pattern in [("ram 3fc9fbc0", r"[0-9a-f]{2}"), ("heap", r"\d"), ("tasks", r"(?i)kshell"),
                                 ("ps", r"\binit\b"), ("ps", r"\bsh\b"), ("part", r"Slot +Type"),
                                 ("sd", r"\d"), ("mount", r"/rom"), ("help", r"Commands by section"),
                                 ("mmap", r"\w"), ("pwd", r"/")]:
            out = "\n".join(k(b, command))
            assert re.search(pattern, out), f"{command}: no {pattern!r} in:\n{out}"
            assert "no such command" not in out.lower(), f"{command}: {out}"
        out = "\n".join(k(b, "nosuchcmd"))
        assert out, "no message for an unknown command"
    finally:
        leave(b)


def test_file_commands(b):
    enter(b)
    try:
        k(b, f"cd {WORKDIR}")
        assert k(b, "pwd") == [WORKDIR]
        start = b.uart.size()
        b.send("write kf.txt\r")
        time.sleep(0.3)
        b.send("first line\r")
        time.sleep(0.2)
        b.send("second\r")
        time.sleep(0.2)
        b.send("\r")
        b.wait_for(KPROMPT, 5, start=start + 20)
        b.quiet(0.3)
        assert k(b, "cat kf.txt") == ["first line", "second"], k(b, "cat kf.txt")
        k(b, "cp kf.txt kf2.txt")
        k(b, "mv kf2.txt kf3.txt")
        k(b, "mkdir kd")
        listing = "\n".join(k(b, "ls"))
        for name in ("kf.txt", "kf3.txt", "kd"):
            assert name in listing, f"{name} not in ls:\n{listing}"
        assert "kf2.txt" not in listing, listing
        k(b, "rmdir kd")
        k(b, "rm kf3.txt")
        hex_dump = "\n".join(k(b, "catb kf.txt"))
        assert "66 69 72 73" in hex_dump.lower(), hex_dump
    finally:
        leave(b)
    out, _ = b.run("cat kf.txt; ls")
    assert out == ["first line", "second", "kf.txt"], out


def test_runs_programs(b):
    enter(b)
    try:
        out = k(b, "/rom/tests/hello")
        assert "Hello, world!" in out, out
        out = k(b, "/rom/tests/count 2", timeout=5)
        assert out[-2:] == ["1", "2"], out
    finally:
        leave(b)


def test_ps_and_kill_a_job_from_sh(b):
    b.run("/rom/tests/count 60 > /dev/null &")
    enter(b)
    try:
        ps = k(b, "ps")
        rows = [l for l in ps if "count" in l]
        assert rows, "count not in ps:\n" + "\n".join(ps)
        pid = re.search(r"\d+", rows[0]).group(0)
        k(b, f"kill {pid}")
        time.sleep(0.5)
        ps = k(b, "ps")
        # Killed; sh reaps it once kshell gives the terminal back.
        assert all("killed" in l for l in ps if "count" in l), "\n".join(ps)
    finally:
        start = b.uart.size()
        leave(b)   # sh reaps the job and prints its notice before the next prompt
    assert re.search(r"\[\d+\] (killed|exit)", b.output_since(start)), b.output_since(start)


def test_hidden_tty_waits_for_kshell_to_exit(b):
    # A background job's terminal writes wait while kshell is on the screen.
    b.run("sh -c 'sleep 1; echo LATE-OUTPUT' &")
    seen = enter(b)
    start = b.uart.size()
    time.sleep(2.5)
    during = b.output_since(start)
    assert "LATE-OUTPUT" not in seen + during, "the hidden TTY wrote while kshell was shown"
    start = b.uart.size()
    b.send("exit\r")
    b.wait_for(r"LATE-OUTPUT", 5, start=start)
    b.quiet(0.3)
    b.sync()


def test_alternate_screen(b):
    start = b.uart.size()
    enter(b)
    entered = b.uart.text(start)
    start = b.uart.size()
    leave(b)
    left = b.uart.text(start)
    assert "\x1b[?1049h" in entered, repr(entered[:80])
    assert "\x1b[?1049l" in left, repr(left[:80])


def test_gpu_command(b):
    if not b.card:
        raise Skip("no graphics card")
    enter(b)
    try:
        out = "\n".join(k(b, "gpu"))
        assert out and "error" not in out.lower(), out
    finally:
        leave(b)
