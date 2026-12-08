"""vi (neatvi): open, edit, save, quit, search, substitute, undo, Ctrl-C as Esc."""

import re
import time

from run import TestFailure

ESC = "\x1b"
PROMPT = r"\$ (\x1b\[K)?$"


def keys(b, text, pause=0.15):
    """Type into vi. Key sequences (arrows) go in one write; a lone Esc goes
    alone with a pause after it, so vi (and the TTY's 20 ms escape wait) don't
    take it for the start of a key sequence."""
    for part in re.split(r"(\x1b\[[0-9;]*[A-Za-z~]|\x1b)", text):
        if not part:
            continue
        b.send(part)
        time.sleep(pause if part == ESC else 0.05)


def vi(b, args, typed):
    start = b.uart.size()
    b.send(f"vi {args}\r")
    b.quiet(0.8)
    keys(b, typed)
    b.wait_for(PROMPT, 10, start=start + 10)
    b.quiet(0.3)
    return start


def expect_file(b, name, lines):
    out, status = b.run(f"cat {name}")
    if out != lines or status != 0:
        raise TestFailure(f"{name}: expected {lines!r}, got {out!r}")


def test_new_file_insert_and_save(b):
    vi(b, "new.txt", "ihello vi" + ESC + ":wq\r")
    expect_file(b, "new.txt", ["hello vi"])


def test_delete_a_line(b):
    b.run(r"printf 'one\ntwo\nthree\n' > e.txt")
    vi(b, "e.txt", "jdd:wq\r")
    expect_file(b, "e.txt", ["one", "three"])


def test_quit_without_saving(b):
    b.run(r"printf 'keep\n' > k.txt")
    vi(b, "k.txt", "dd:q!\r")
    expect_file(b, "k.txt", ["keep"])


def test_q_refuses_with_changes(b):
    b.run(r"printf 'x\n' > q.txt")
    start = b.uart.size()
    b.send("vi q.txt\r")
    b.quiet(0.8)
    keys(b, "dd:q\r")
    b.quiet(0.5)
    left_early = b.uart.text(start).rstrip().endswith("$")
    keys(b, ":q!\r")
    b.wait_for(PROMPT, 10, start=start + 10)
    b.quiet(0.3)
    expect_file(b, "q.txt", ["x"])
    assert not left_early, "vi quit with unsaved changes"


def test_substitute_search_and_undo(b):
    b.run(r"printf 'alpha\nbeta\ngamma\n' > s.txt")
    vi(b, "s.txt", ":%s/a/A/g\r/gAmmA\rx" + "u" + "G" + "dd" + "u" + ":wq\r")
    expect_file(b, "s.txt", ["AlphA", "betA", "gAmmA"])


def test_open_line_counts_and_dot(b):
    b.run(r"printf 'a\n' > o.txt")
    vi(b, "o.txt", "oline" + ESC + "3." + ":wq\r")
    expect_file(b, "o.txt", ["a", "line", "line", "line", "line"])


def test_yank_and_put(b):
    # (neatvi has no arrow keys: upstream reads none of the ESC [ sequences.)
    b.run(r"printf '1\n2\n3\n' > y.txt")
    vi(b, "y.txt", "yyjjp:wq\r")
    expect_file(b, "y.txt", ["1", "2", "3", "1"])


def test_ctrl_c_acts_as_esc(b):
    vi(b, "c.txt", "iabc\x03:wq\r")
    expect_file(b, "c.txt", ["abc"])


def test_shell_commands_are_refused(b):
    start = b.uart.size()
    b.send("vi r.txt\r")
    b.quiet(0.8)
    keys(b, ":!ls\r")
    b.wait_for(r"shell commands are not supported here", 5, start=start)
    keys(b, ESC + ":q!\r")
    b.wait_for(PROMPT, 10, start=start + 10)
    b.quiet(0.3)


def test_utf8_text(b):
    vi(b, "u.txt", "iação 日本" + ESC + "0x:wq\r")
    expect_file(b, "u.txt", ["ção 日本"])


def test_page_keys_act_as_ctrl_f_and_b(b):
    # Page Down/Up (ESC [ 6 ~ / 5 ~, also with a modifier) mean ^F and ^B; the
    # GUI terminal sends them as such, and neatvi alone would skip them.
    b.run("seq 1 200 > p1.txt; cp p1.txt p2.txt; cp p1.txt p3.txt")
    vi(b, "p1.txt", ESC + "[6~dd:wq\r")
    vi(b, "p2.txt", "\x06dd:wq\r")
    out1, _ = b.run("cat p1.txt")
    out2, _ = b.run("cat p2.txt")
    if len(out1) != 199 or out1 != out2:
        raise TestFailure("Page Down is not Ctrl-F: %d lines vs %d" % (len(out1), len(out2)))
    vi(b, "p3.txt", ESC + "[6;2~" + ESC + "[6~" + ESC + "[5~dd:wq\r")
    out3, _ = b.run("cat p3.txt")
    if len(out3) != 199 or out3 == out1:
        raise TestFailure("Page Up did not go back a page")


def test_home_end_keys_act_as_0_and_dollar(b):
    # Home/End (ESC [ H / F from the GUI terminal, ESC [ 1~ / 4~ elsewhere).
    vi(b, "he.txt", "iabc def" + ESC + ESC + "[Hx" + ESC + "[Fx:wq\r")
    expect_file(b, "he.txt", ["bc de"])
    vi(b, "he2.txt", "iabc def" + ESC + ESC + "[1~x" + ESC + "[4~x:wq\r")
    expect_file(b, "he2.txt", ["bc de"])
