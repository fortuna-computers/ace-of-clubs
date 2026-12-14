"""Interactive tests: sh's line editor, Tab completion, Ctrl-C/Ctrl-D, .shrc,
raw-mode programs, job notices. Each test types keys at sh's prompt and then
checks the result, mostly through a file the command wrote."""

import re
import time

from run import Skip, TestFailure

LEFT, RIGHT, UP, DOWN = "\x1b[D", "\x1b[C", "\x1b[A", "\x1b[B"
HOME, END, DELETE = "\x1b[H", "\x1b[F", "\x1b[3~"
CTRL = {c: chr(ord(c) - 96) for c in "acdeklu"}
BACKSPACE = "\x7f"
PROMPT = r"\$ (\x1b\[K)?$"


def type_line(b, keys, settle=0.3):
    """Type `keys` (escape sequences one write each, so none is cut) and wait for the prompt."""
    start = b.uart.size()
    for part in re.split(r"(\x1b\[[0-9;]*[A-Za-z~])", keys):
        if part:
            b.send(part)
            time.sleep(0.05)
    b.wait_for(PROMPT, 10, start=start)
    b.quiet(settle)
    return start


def expect_file(b, name, lines):
    out, status = b.run(f"cat {name}")
    if out != lines or status != 0:
        raise TestFailure(f"{name}: expected {lines!r}, got {out!r} (status {status})")


def send_ctrl_c(b, tries=5):
    """Send Ctrl-C until the TTY echoes ^C; return when the one that got
    through was sent. The UART now and then garbles a received byte
    (run.py `send`), and a lost Ctrl-C would read as a slow kill."""
    for _ in range(tries):
        mark = b.uart.size()
        sent = time.monotonic()
        b.send("\x03")
        try:
            b.wait_for(r"\^C", 0.5, start=mark)
            return sent
        except TestFailure:
            b.uart.mark("Ctrl-C not echoed (garbled?), sending it again")
    raise TestFailure(f"no ^C echo after {tries} Ctrl-Cs")


def test_ctrl_a_and_ctrl_e(b):
    type_line(b, "cho x1 > o" + CTRL["a"] + "e" + CTRL["e"] + "y\r")
    expect_file(b, "oy", ["x1"])


def test_ctrl_k_kills_to_end(b):
    type_line(b, "echo keep > k1 garbage" + LEFT * 8 + CTRL["k"] + "\r")
    expect_file(b, "k1", ["keep"])


def test_ctrl_u_drops_line(b):
    type_line(b, "echo junk > j1" + CTRL["u"] + "echo good > j2\r")
    expect_file(b, "j2", ["good"])
    out, _ = b.run("ls j1")
    assert "No such file" in out[0], out


def test_backspace_and_delete(b):
    type_line(b, "echo abx" + BACKSPACE + "c > b1\r")
    expect_file(b, "b1", ["abc"])
    type_line(b, "Xecho del > d1" + HOME + DELETE + "\r")
    expect_file(b, "d1", ["del"])


def test_cursor_left_right_insert(b):
    type_line(b, "echo ac > lr" + LEFT * 6 + "b" + END + "2\r")
    expect_file(b, "lr2", ["abc"])


def test_backspace_erases_a_whole_utf8_character(b):
    type_line(b, "echo açã" + BACKSPACE + "ão > u8\r")
    expect_file(b, "u8", ["ação"])


def test_history_up_down(b):
    type_line(b, "echo hist1 > hf\r")
    type_line(b, "rm hf\r")
    type_line(b, UP + UP + "\r")
    expect_file(b, "hf", ["hist1"])
    type_line(b, "echo other > ho\r")
    # Up twice and Down once: the line before the last one.
    type_line(b, "rm ho\r")
    type_line(b, UP + UP + UP + DOWN + "\r")
    expect_file(b, "ho", ["other"])


def test_tab_completes_a_file(b):
    b.run("echo completed-content > uniquename.txt")
    start = type_line(b, "cat uniq\t\r")
    assert "completed-content" in b.output_since(start), b.output_since(start)


def test_tab_completes_a_program_and_lists_choices(b):
    start = type_line(b, "printen\tHOME\r")
    assert "/sd/home" in b.output_since(start), b.output_since(start)
    start = b.uart.size()
    b.send("se")
    time.sleep(0.2)
    b.send("\t")
    time.sleep(0.3)
    b.send("\t")
    b.quiet(0.5)
    listed = b.output_since(start)
    b.send(CTRL["u"])
    b.sync()
    assert "sed" in listed and "seq" in listed and "set" in listed, listed


def test_tab_escapes_spaces(b):
    b.run("echo spaced > 'my file.txt'")
    start = type_line(b, "cat my\t\r")
    assert "spaced" in b.output_since(start), b.output_since(start)


def test_ctrl_l_clears_the_screen(b):
    start = b.uart.size()
    b.send("\x0c")
    b.wait_for(r"\x1b\[H\x1b\[2J", 3, start=start)
    b.quiet(0.3)
    b.sync()


def test_ctrl_c_drops_the_typed_line(b):
    type_line(b, "echo never > cc" + "\x03")
    out, _ = b.run("ls cc")
    assert "No such file" in out[0], out


def test_ctrl_c_stops_a_pipeline(b):
    # count's output into a pipe is block-buffered: nothing to wait for but time.
    start = b.uart.size()
    b.send("/sys/tests/count 100 | cat | cat\r")
    time.sleep(2)
    t = time.monotonic()
    b.send("\x03")
    b.wait_for(PROMPT, 3, start=start)
    took = time.monotonic() - t
    status = b.last_status()
    assert status == 130, f"exit status {status}, expected 130"
    assert took < 2, f"prompt came back after {took:.1f} s"


def test_ctrl_c_stops_a_program(b):
    start = b.uart.size()
    b.send("/sys/tests/count 100\r")
    b.wait_for(r"\n2\r?\n", 5, start=start)
    b.send("\x03")
    b.wait_for(PROMPT, 3, start=start)
    assert b.last_status() == 130


def test_ctrl_c_stops_a_program_with_busy_threads(b):
    # Its main thread sleeps (stops at once); its 3 spinning threads never
    # reach a check, so they are stopped by force after 2 s.
    start = b.uart.size()
    b.send("/sys/tests/threadtest busy 3\r")
    time.sleep(1)
    t = send_ctrl_c(b)
    b.wait_for(PROMPT, 6, start=start)
    took = time.monotonic() - t
    assert b.last_status() == 130
    assert took < 4, f"prompt came back after {took:.1f} s"


def test_ctrl_c_stops_sleep_at_once(b):
    start = b.uart.size()
    b.send("sleep 30\r")
    time.sleep(1)
    t = time.monotonic()
    b.send("\x03")
    b.wait_for(PROMPT, 3, start=start)
    assert time.monotonic() - t < 1, "sleep took too long to stop"
    assert b.last_status() == 130


def test_poll_wakes_on_typed_input(b):
    start = b.uart.size()
    b.send("/sys/tests/polltest wait\r")
    b.wait_for(r"waiting\r?\n", 5, start=start)
    b.send("typed\r")
    b.wait_for(r"stdin: typed\r?\n", 3, start=start)
    b.wait_for(PROMPT, 3, start=start)
    assert b.last_status() == 0


def test_ctrl_c_stops_poll(b):
    start = b.uart.size()
    b.send("/sys/tests/polltest wait\r")
    b.wait_for(r"waiting\r?\n", 5, start=start)
    t = time.monotonic()
    b.send("\x03")
    b.wait_for(PROMPT, 3, start=start)
    assert time.monotonic() - t < 1, "poll took too long to stop"
    assert b.last_status() == 130


def test_ctrl_c_stops_socket_wait(b):
    for mode in ("accept", "recv"):
        start = b.uart.size()
        b.send(f"/sys/tests/socktest {mode}\r")
        b.wait_for(r"waiting\r?\n", 5, start=start)
        t = time.monotonic()
        b.send("\x03")
        b.wait_for(PROMPT, 3, start=start)
        assert time.monotonic() - t < 1, f"{mode} took too long to stop"
        assert b.last_status() == 130


def test_ctrl_d_ends_input(b):
    start = b.uart.size()
    b.send("cat > typed.txt\r")
    time.sleep(0.5)
    b.send("line one\r")
    time.sleep(0.2)
    b.send("line two\r")
    time.sleep(0.2)
    b.send(CTRL["d"])
    b.wait_for(PROMPT, 5, start=start)
    expect_file(b, "typed.txt", ["line one", "line two"])


def test_canonical_mode_editing_in_a_program(b):
    # The TTY's own line editor (cat reads in line mode): Backspace and Ctrl-U.
    start = b.uart.size()
    b.send("cat > canon.txt\r")
    time.sleep(0.5)
    b.send("wrong" + CTRL["u"] + "rigx" + BACKSPACE + "ht\r")
    time.sleep(0.2)
    b.send(CTRL["d"])
    b.wait_for(PROMPT, 5, start=start)
    expect_file(b, "canon.txt", ["right"])


def test_program_reads_typed_lines(b):
    start = b.uart.size()
    b.send("/sys/tests/upper\r")
    time.sleep(0.5)
    b.send("shout\r")
    b.wait_for(r"SHOUT", 3, start=start)
    b.send("\r")
    b.wait_for(PROMPT, 3, start=start)


def test_isig_off_reads_ctrl_c_as_a_byte(b):
    start = b.uart.size()
    b.send("/sys/tests/winsize isig\r")
    b.wait_for(r"press Ctrl-C", 3, start=start)
    time.sleep(0.2)
    b.send("\x03")
    b.wait_for(r"read 1 byte\(s\): 0x03", 3, start=start)
    b.wait_for(PROMPT, 3, start=start)


def test_ctrl_d_on_empty_line_exits_a_nested_sh(b):
    start = b.uart.size()
    b.send("sh\r")
    b.wait_for(PROMPT, 5, start=start + 5)
    b.quiet(0.3)
    start = b.uart.size()
    b.send(CTRL["d"])
    b.wait_for(r"exit\r?\n", 3, start=start)
    b.wait_for(PROMPT, 5, start=start)
    b.sync()


def test_new_shell_starts_in_home(b):
    # init starts each shell in $HOME (3.13); the battery's own cwd is /sd/tmp/bt
    b.run("mkdir -p /sd/home")
    start = b.uart.size()
    b.send(CTRL["d"])
    b.wait_for(r"exit\r?\n", 3, start=start)
    b.wait_for(PROMPT, 5, start=start)
    b.quiet(0.3)
    out, status = b.run("pwd")
    if out != ["/sd/home"] or status != 0:
        raise TestFailure(f"new shell: pwd expected ['/sd/home'], got {out!r} (status {status})")
    b.run("cd /sd/tmp/bt")
    b.sync()


def test_shrc_runs_at_start(b):
    b.run(r"printf 'alias rcok=\"echo rc works\"\nnosuch_cmd_x\necho second line ran\n' > .shrc")
    start = b.uart.size()
    b.send("env HOME=/sd/tmp/bt sh\r")
    b.wait_for(r"second line ran", 5, start=start)
    b.wait_for(PROMPT, 5, start=start)
    b.quiet(0.3)
    seen = b.output_since(start)
    assert "nosuch_cmd_x: command not found" in seen, seen
    start = type_line(b, "rcok\r")
    assert "rc works" in b.output_since(start), b.output_since(start)
    type_line(b, "exit\r")
    b.sync()


def test_background_job_notice(b):
    start = type_line(b, "/sys/tests/count 1 &\r")
    assert re.search(r"\[\d+\]", b.output_since(start)), b.output_since(start)
    time.sleep(1.5)
    start = type_line(b, "\r")
    seen = b.output_since(start)
    assert re.search(r"\[\d+\] done  /sys/tests/count 1", seen), seen


def test_ls_colors_directories_on_a_terminal(b):
    b.run("mkdir colordir")
    start = b.uart.size()
    b.run("ls -d colordir")
    raw = b.uart.text(start)
    assert re.search(r"\x1b\[[0-9;]*34[0-9;]*mcolordir", raw), repr(raw[-200:])
    out, _ = b.run("ls -d colordir | cat")
    raw = b.uart.text(start)
    assert out == ["colordir"], out


def test_tail_f_follows_a_growing_file(b):
    b.run("echo first > grow.txt")
    b.run("sh -c 'sleep 2; echo second >> grow.txt' &")
    start = b.uart.size()
    b.send("tail -f grow.txt\r")
    try:
        b.wait_for(r"second", 6, start=start)
    finally:
        b.send("\x03")
        b.wait_for(PROMPT, 3, start=start)
        b.quiet(0.5)


def test_reading_a_file_another_process_writes(b):
    # FatFs refuses a second open of a file open for writing (seen 2026-12-06:
    # "Permission denied"); this checks whether that changed.
    b.run("sh -c 'sleep 3' > busy.txt &")
    time.sleep(0.5)
    out, status = b.run("cat busy.txt")
    time.sleep(3)
    assert status == 0, f"cat of a file open for writing elsewhere: {out}"


def test_window_size_report_is_taken_out_of_input(b):
    # A size report typed in the middle of a line changes the size and never
    # reaches sh.
    start = b.uart.size()
    b.send("echo before")
    b.send("\x1b[8;30;100t")
    time.sleep(0.1)
    b.send(" after > ws1\r")
    b.wait_for(PROMPT, 5, start=start)
    expect_file(b, "ws1", ["before after"])
    out, _ = b.run("/sys/tests/winsize")
    assert out == ["30 rows, 100 columns"], out
    if b.winsize:   # put the card's size back
        b.send("\x1b[8;%d;%dt" % b.winsize)
        b.sync()


def test_long_burst_input(b):
    # ~500 bytes in one gap-free burst (no pacing), like a paste: none may be
    # lost on the board. The link itself flips bits in long bursts now and
    # then, even with Wi-Fi off (README "Typing"; 2026-12-06 every 'x' after
    # ~200 bytes read as 0xe1), so the bytes the TTY got are counted on the
    # debug port's mirror (`tty0 < "..."`): many fewer fail, garbled ones skip.
    payload = "x" * 480
    line = f"echo {payload} > burst.txt\r"
    start, mirror = b.uart.size(), b.debug.size()
    b.send(line, paced=False)
    try:
        b.wait_for(PROMPT, 5, start=start + 480)
    except TestFailure:
        pass   # a garbled Enter leaves the line unfinished: counted below
    b.interrupt()
    got = "".join(m.group(1).encode("latin-1").decode("unicode_escape")
                  for m in re.finditer(r'tty0 < "(.*)"\r?\n', b.debug.text(mirror)))
    got = got[:got.find("\x03")] if "\x03" in got else got   # the interrupt's Ctrl-C
    # A slip in the framing can merge or split a byte or two; a buffer
    # overrun on the board would lose a FIFO's worth (dozens or more).
    assert len(got) >= len(line) - 16, f"the TTY got {len(got)} of {len(line)} bytes"
    out, _ = b.run("cat burst.txt")
    if out != [payload]:
        raise Skip("the link garbled bytes in the burst (none lost)")


def test_ping_stops_on_ctrl_c_with_statistics(b):
    # ping turns ISIG off and reads the Ctrl-C byte itself (task 8.14): the
    # statistics come out, and the terminal is back to normal afterwards.
    start = b.uart.size()
    b.send("ping 127.0.0.1\r")
    b.wait_for(r"icmp_seq=2 ", 6, start=start)
    b.send("\x03")
    b.wait_for(r"packets transmitted, \d+ received", 3, start=start)
    b.wait_for(PROMPT, 3, start=start)
    assert b.last_status() == 0
    start = b.uart.size()
    b.send("sleep 30\r")
    time.sleep(1)
    b.send("\x03")
    b.wait_for(PROMPT, 3, start=start)
    assert b.last_status() == 130
