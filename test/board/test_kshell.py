"""kshell, entered from sh's `kshell` built-in: inspection, files, the
editor, the freeze (nothing else runs while kshell is up), kill on exit,
`exit` back to sh."""

import re
import time

import run

from run import Skip, TestFailure, WORKDIR

KPROMPT = r"\r?\n?[^\r\n]*> $"
NUMBER = r"(?m)(?:^|\$ (?:\x1b\[K)?)(\d)\r?$"   # a line of count's output, maybe after sh's prompt


def radio_off(b):
    """Wi-Fi off until the next boot. With the radio on, nearly every line
    typed into kshell arrives garbled over the UART (2026-12-07: 30 of 30
    lines; 0 of 30 with it off): the freeze spins both cores, and the
    link's bit flips grow with Wi-Fi and CPU load (README "Typing"). `wifi
    off` also saves the setting, so the card's settings file is put back
    at once. Once per boot (the runner boots before each file)."""
    if getattr(b, "radio_off_boot", None) == b.boot_at:
        return
    conf, saved = "/sd/etc/system.conf", "/sd/tmp/kshell.conf"   # not in WORKDIR: a test lists it
    out, _ = b.run(f"cp {conf} {saved}; echo $?")
    had_file = out[-1:] == ["0"]
    _, status = b.run("wifi off")
    assert status == 0, "wifi off failed"
    b.run(f"cp {saved} {conf}" if had_file else f"rm {conf}")
    b.radio_off_boot = b.boot_at


def enter(b):
    radio_off(b)
    start = b.uart.size()
    b.send("kshell\r")
    b.wait_for(KPROMPT, 10, start=start + 8)
    b.quiet(0.3)
    return b.output_since(start)


def leave(b):
    """`exit` until sh's prompt shows. A byte lost or garbled on the link
    (README "Typing") would otherwise leave kshell up and every later test
    typing sh lines into it. Enter first ends a half-typed line."""
    for _ in range(3):
        start = b.uart.size()
        b.send("\rexit\r")
        try:
            b.wait_for(r"\$ (\x1b\[K)?$", 3, start=start)
            break
        except TestFailure:
            if not re.search(KPROMPT, b.uart.text(start)):
                break   # not at kshell's prompt either: leave it to sync
    b.quiet(0.3)
    b.sync()


def type_line(b, text):
    """Type a line into kshell, checked by its echo like sh's lines in
    run.py (README "Typing"): a garbled one is erased (Ctrl-U) and typed
    again. Returns the UART offset where the accepted line began."""
    for _ in range(run.TYPE_TRIES):
        start = b.uart.size()
        b.send(text)
        if b.echoed(text, start):
            break
        b.retyped += 1
        b.send("\x15")
        b.quiet(0.2)
    b.send("\r")
    return start


def k(b, command, timeout=10):
    """Run a kshell command; return its output lines."""
    start = type_line(b, command)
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
                                 ("sd", r"\d"), ("mount", r"/sys"), ("help", r"Commands by section"),
                                 ("mmap", r"\w"), ("pwd", r"/"),
                                 ("date", r"\d{4}-\d\d-\d\d|not set")]:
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
        type_line(b, "first line")
        time.sleep(0.2)
        type_line(b, "second")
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


def test_ps_and_kill_a_job_from_sh(b):
    b.run("/sys/tests/count 60 > /dev/null &")
    enter(b)
    try:
        ps = k(b, "ps")
        rows = [l for l in ps if "count" in l]
        assert rows, "count not in ps:\n" + "\n".join(ps)
        pid = re.search(r"\d+", rows[0]).group(0)
        out = k(b, f"kill {pid}")
        assert any("when kshell exits" in l for l in out), out
        # Nothing runs while kshell is up: the kill waits for exit.
        ps = k(b, "ps")
        assert all("to kill" in l for l in ps if "count" in l), "\n".join(ps)
        assert "no such running process" in "\n".join(k(b, "kill 99")), "kill of a bad pid"
    finally:
        start = b.uart.size()
        leave(b)   # the kill happens; sh reaps the job before the next prompt
    assert re.search(r"\[\d+\] (killed|exit)", b.output_since(start)), b.output_since(start)


def test_freeze_stops_programs_and_they_go_on(b):
    # count prints one number a second. While kshell is up it prints none,
    # and after exit it goes on from the next number, with no catching up.
    start = b.uart.size()
    b.send("/sys/tests/count 9 &\r")
    b.wait_for(NUMBER.replace(r"(\d)", "2"), 5, start=start)
    enter(b)
    frozen_at = b.uart.size()
    time.sleep(3)
    during = b.output_since(frozen_at)
    assert not re.search(NUMBER, during), f"count printed while frozen:\n{during}"
    left_at = b.uart.size()
    b.send("exit\r")
    b.wait_for(NUMBER.replace(r"(\d)", "9"), 12, start=left_at)
    b.quiet(0.5)
    numbers = [int(n) for n in re.findall(NUMBER, b.output_since(start))]
    assert numbers == list(range(1, 10)), numbers
    b.sync()


def test_files_on_the_card_while_a_job_writes_there(b):
    # A frozen task may hold the card's lock; priority inheritance lets it
    # finish, so kshell's ls does not hang. tee does the writing; killing
    # seq (stopped cleanly at its pipe write) ends it.
    b.run("seq 100000000 | tee seq.txt > /dev/null &")
    time.sleep(1)
    enter(b)
    try:
        for _ in range(3):
            listing = "\n".join(k(b, f"ls {WORKDIR}"))
            assert "seq.txt" in listing, listing
        ps = k(b, "ps")
        rows = [l for l in ps if l.endswith(" seq")]
        assert rows, "seq not in ps:\n" + "\n".join(ps)
        pid = re.search(r"\d+", rows[0]).group(0)
        k(b, f"kill {pid}")
    finally:
        leave(b)
    b.run("rm seq.txt")


def test_edit_round_trip(b):
    enter(b)
    try:
        k(b, f"cd {WORKDIR}")
        start = b.uart.size()
        b.send("edit ed.txt\r")
        b.wait_for(r"New file", 5, start=start)
        b.send("hello\rworld\r")
        time.sleep(0.3)
        b.send("\x13")           # Ctrl-S
        b.wait_for(r"Saved 12 bytes", 5, start=start)
        quit_at = b.uart.size()
        b.send("\x11")           # Ctrl-Q
        b.wait_for(KPROMPT, 5, start=quit_at)
        b.quiet(0.3)
        assert k(b, "cat ed.txt") == ["hello", "world"], k(b, "cat ed.txt")

        # Change it: down a line, to its end, type; Ctrl-Q asks, n stays.
        start = b.uart.size()
        b.send("edit ed.txt\r")
        b.wait_for(r"line 1/3", 5, start=start)
        b.send("\x1b[B")
        time.sleep(0.1)
        b.send("\x1b[F")
        time.sleep(0.1)
        b.send("!")
        time.sleep(0.2)
        b.send("\x11")
        b.wait_for(r"Quit without saving\? \(y/N\)", 5, start=start)
        b.send("n")
        time.sleep(0.2)
        b.send("\x13")
        b.wait_for(r"Saved 13 bytes", 5, start=start)
        quit_at = b.uart.size()
        b.send("\x11")
        b.wait_for(KPROMPT, 5, start=quit_at)
        b.quiet(0.3)
        assert k(b, "cat ed.txt") == ["hello", "world!"], k(b, "cat ed.txt")
    finally:
        leave(b)


def test_alternate_screen(b):
    start = b.uart.size()
    enter(b)
    entered = b.uart.text(start)
    start = b.uart.size()
    leave(b)
    left = b.uart.text(start)
    assert "\x1b[?1049h" in entered, repr(entered[:80])
    assert "\x1b[?1049l" in left, repr(left[:80])


def test_audio_command(b):
    enter(b)
    try:
        def frames():
            out = "\n".join(k(b, "audio"))
            m = re.search(r"frames (\d+)", out)
            assert m, out
            return int(m.group(1)), out
        before, _ = frames()
        out = "\n".join(k(b, "audio tone 440 200"))
        assert "error" not in out.lower() and "failed" not in out.lower(), out
        after, _ = frames()
        assert after - before >= 8820, (before, after)
        k(b, "audio speaker off")
        _, out = frames()
        assert "speaker off" in out, out
        k(b, "audio speaker on")
        _, out = frames()
        assert "speaker on" in out, out
        assert "error" not in out.lower(), out
    finally:
        leave(b)


def test_audio_mixer(b):
    def state():
        out = "\n".join(k(b, "audio"))
        m = re.search(r"mixer (\w+), volume (\d+), blocks (\d+)", out)
        assert m, out
        return m.group(1), int(m.group(2)), int(m.group(3))
    enter(b)
    try:
        mode, volume, before = state()
        assert mode == "idle", mode
        out = "\n".join(k(b, "audio mixtest"))
        assert "armed" in out, out
    finally:
        leave(b)
    time.sleep(2)
    enter(b)
    try:
        mode, volume, after = state()
        assert mode == "idle", mode
        assert 165 <= after - before <= 190, (before, after)
        out = "\n".join(k(b, "audio volume 30"))
        assert "volume 30" in out, out
        _, v, _ = state()
        assert v == 30, v
        out = "\n".join(k(b, "audio volume %d" % volume))
        assert "volume %d" % volume in out, out
    finally:
        leave(b)


def test_audio_volume_save(b):
    def state():
        out = "\n".join(k(b, "audio"))
        m = re.search(r"volume (\d+), blocks \d+, limited \d+, beeps \d+, saves (\d+), save failures (\d+)", out)
        assert m, out
        return int(m.group(1)), int(m.group(2)), int(m.group(3))
    enter(b)
    try:
        start, saves, errors = state()
        final = 41 if start == 40 else 40   # must differ from what is saved
        for v in list(range(31, 40)) + [final]:
            out = "\n".join(k(b, "audio volume %d" % v))
            assert "volume %d" % v in out, out
    finally:
        leave(b)
    time.sleep(2)
    enter(b)
    try:
        v, now, now_errors = state()
        assert v == final, v
        assert now == saves + 1, (saves, now)
        assert now_errors == errors, (errors, now_errors)
        k(b, "audio volume 50")
    finally:
        leave(b)


def test_audio_beep(b):
    def counters():
        out = "\n".join(k(b, "audio"))
        m = re.search(r"blocks (\d+), limited \d+, beeps (\d+)", out)
        assert m, out
        return int(m.group(1)), int(m.group(2))
    enter(b)
    try:
        blocks, beeps = counters()
        out = "\n".join(k(b, "audio beep"))
        assert "armed" in out, out
    finally:
        leave(b)
    time.sleep(1)
    enter(b)
    try:
        blocks2, beeps2 = counters()
        assert beeps2 == beeps + 1, (beeps, beeps2)
        assert 17 <= blocks2 - blocks <= 22, (blocks, blocks2)
    finally:
        leave(b)


def test_audio_pcm(b):
    def counters():
        out = "\n".join(k(b, "audio"))
        m = re.search(r"blocks (\d+)", out)
        p = re.search(r"pcm (\d+)/2, underruns (\d+)", out)
        assert m and p, out
        return int(m.group(1)), int(p.group(1)), int(p.group(2))
    enter(b)
    try:
        blocks, pcm, _ = counters()
        assert pcm == 0
        out = "\n".join(k(b, "audio pcmtest"))
        assert "plays after kshell exits" in out, out
    finally:
        leave(b)
    time.sleep(1)
    enter(b)
    try:
        blocks2, pcm2, _ = counters()
        assert pcm2 == 0, pcm2
        assert blocks2 - blocks >= 30, (blocks, blocks2)
    finally:
        leave(b)


def test_audio_synth(b):
    def busy():
        out = "\n".join(k(b, "audio"))
        m = re.search(r"synth (\d+) of 16 channels busy", out)
        assert m, out
        return int(m.group(1))
    enter(b)
    try:
        assert busy() == 0
        out = "\n".join(k(b, "audio synthtest"))
        assert "plays after kshell exits" in out, out
    finally:
        leave(b)
    time.sleep(0.8)
    enter(b)
    try:
        assert 1 <= busy() <= 2
    finally:
        leave(b)
    time.sleep(3)
    enter(b)
    try:
        assert busy() == 0
    finally:
        leave(b)


def test_synth_exit_cleanup(b):
    """A program that ends with notes playing leaves no channel busy.
    (`.t` files can't drive kshell, so the check is here.)"""
    out = b.run("/sys/tests/synthtest hold")
    assert str(out).count("handle") == 4, out
    time.sleep(1)
    enter(b)
    try:
        out = "\n".join(k(b, "audio"))
        assert "synth 0 of 16" in out, out
    finally:
        leave(b)


def test_gpu_command(b):
    if not b.card:
        raise Skip("no graphics card")
    enter(b)
    try:
        out = "\n".join(k(b, "gpu"))
        assert out and "error" not in out.lower(), out
    finally:
        leave(b)
