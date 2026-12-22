"""cpm (14.26b, 18.8.1): RunCPM in the terminal: CCP prompt, DIR, MBASIC, the drives (A:-D: the
read-only ROM disk's /sys/cpm/A-D, E: and F: on the SD card), the command search over A:-D:,
programs finding their files on their own drive, the 18.8.2a programs (NSWEEP, F83, Ladder,
Catchum, Sargon), A:README.TXT, EXIT and the terminal afterwards."""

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


def start_cpm(b, prepare=()):
    """Run cpm at sh's prompt, on a clean SD card (then the shell commands in `prepare`);
    return the UART offset where it began."""
    b.run("rm -rf /sd/cpm/B /sd/cpm/E /sd/cpm/F")
    for command in prepare:
        b.run(command)
    start = b.uart.size()
    b.send("cpm\r")
    b.wait_for(r"E0>", 20, start=start)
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
    cpm(b, "A:\r", r"A0>", start)
    shown = cpm(b, "DIR\r", r"PIP\s+COM", start)
    assert "EXIT" in shown, shown
    cpm(b, "E:\r", r"E0>", start)
    leave(b, start)
    out, status = b.run("echo ok")
    assert out == ["ok"] and status == 0, (out, status)


@guarded
def test_mbasic_is_found_on_b_and_saves_to_e(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)   # on B:, found by the command search
    cpm(b, "PRINT 2+3\r", r"\b5\b", start)
    cpm(b, '10 PRINT "HI"\r', r'PRINT "HI"\s*\n', start)   # a program line gets no Ok
    cpm(b, 'SAVE "T.BAS",A\r', r"Ok", start)
    cpm(b, "SYSTEM\r", r"E0>", start)
    cpm(b, "DIR\r", r"T\s+BAS", start)
    leave(b, start)
    out, status = b.run("ls /sd/cpm/E/0")
    assert out == ["T.BAS"] and status == 0, (out, status)


@guarded
def test_backspace_erases_in_mbasic(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    b.send("PRINT 1X")
    b.send("\x7f")                      # what term's Backspace sends
    cpm(b, "2\r", r"\b12\b", start)   # PRINT 1X would end in a Syntax error
    cpm(b, "SYSTEM\r", r"E0>", start)
    leave(b, start)


@guarded
def test_arrow_and_editing_keys_become_wordstar_keys(b):
    # (what the terminal sends, what CP/M gets)
    keys = [
        ("\x1b[A", [5]), ("\x1b[B", [24]), ("\x1b[D", [19]), ("\x1b[C", [4]), ("\x1bOA", [5]),
        ("\x1b[2~", [22]), ("\x1b[3~", [7]),
        ("\x1b[H", [17, 19]), ("\x1b[1~", [17, 19]), ("\x1b[F", [17, 4]), ("\x1b[4~", [17, 4]),
        ("\x1b[1;5D", [1]), ("\x1b[1;5C", [6]), ("\x1b[1;5H", [17, 18]),
        ("\x1bOP", [27, 79, 80]),          # F1: unchanged
        ("\x1b[5~", [27, 91, 53, 126]),    # PgUp: unchanged
        ("\x1b", [27]), ("\x1b[A", [5]),  # Esc with a sequence right behind it
    ]
    typed = "".join(sent for sent, _ in keys)
    expected = [code for _, codes in keys for code in codes] + [27, 90]
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    # One INPUT$ for all of them: between statements MBASIC would take a ^S for itself.
    cpm(b, f'10 PRINT "GO":A$=INPUT$({len(expected)})\r', r"INPUT\$\(\d+\)\s*\n", start)
    cpm(b, "20 FOR I=1 TO LEN(A$):PRINT ASC(MID$(A$,I));:NEXT\r", r"NEXT\s*\n", start)
    cpm(b, "RUN\r", r"GO\r*\n", start)
    at = b.uart.size()
    b.send(typed)
    b.send("\x1b")          # a lone Esc: nothing follows in time
    time.sleep(0.5)
    b.send("Z")
    b.wait_for(r"Ok", 15, start=at)
    got = [int(n) for n in re.findall(r"\d+", b.uart.text(at).split("Ok")[0])]
    assert got == expected, got
    # Ctrl+End is ^Q ^C, and MBASIC breaks on the ^C: it cannot be read with the others.
    cpm(b, "RUN\r", r"GO\r*\n", start)
    at = b.uart.size()
    b.send("\x1b[1;5F")
    b.wait_for(r"Ok", 15, start=at)
    cpm(b, "SYSTEM\r", r"E0>", start)
    leave(b, start)


@guarded
def test_high_bytes_are_cp437(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    # UTF-8 for a full block and a horizontal line; b.uart.text() keeps one character per byte.
    cpm(b, "PRINT CHR$(219);CHR$(196)\r", "\u2588\u2500".encode().decode("latin-1"), start)
    cpm(b, "SYSTEM\r", r"E0>", start)
    leave(b, start)


@guarded
def test_bare_lf_keeps_the_column(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    # ESC D (index), not the tty's CR LF
    cpm(b, 'PRINT "AB";CHR$(10);"CD"\r', "AB\x1bDCD", start)
    cpm(b, "SYSTEM\r", r"E0>", start)
    leave(b, start)


@guarded
def test_rom_drives_are_read_only(b):
    start = start_cpm(b)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
    cpm(b, '10 PRINT "X"\r', r'PRINT "X"\s*\n', start)
    for drive in "ABCD":
        cpm(b, f'SAVE "{drive}:W.BAS",A\r', r"R/O", start)
        b.send("x")                  # the BDOS error waits for a key, then restarts CP/M
        b.wait_for(r"E0>", 10, start=start + 20)
        cpm(b, "MBASIC\r", r"Ok", start, timeout=30)
        cpm(b, '10 PRINT "X"\r', r'PRINT "X"\s*\n', start)
    cpm(b, "SYSTEM\r", r"E0>", start)
    leave(b, start)
    for drive in "ABCD":
        out, status = b.run(f"ls /sys/cpm/{drive}/0")
        assert "W.BAS" not in out, (drive, out)


@guarded
def test_rom_drives_are_the_same_files(b):
    start = start_cpm(b)
    cpm(b, "DIR B:\r", r"MBASIC\s+COM", start)
    cpm(b, "DIR D:\r", r"ZORK1\s+COM", start)
    leave(b, start)
    out, status = b.run("ls /sys/cpm/A/0")
    assert "EXIT.COM" in out and "PIP.COM" in out and "C.COM" in out, out
    out, status = b.run("ls /sys/cpm/B/0")
    assert "MBASIC.COM" in out and "TURBO.COM" in out, out
    out, status = b.run("ls /sys/cpm/C/0")
    assert "WS.COM" in out and "SC2.COM" in out, out
    out, status = b.run("ls /sys/cpm/D/0")
    assert "ZORK1.COM" in out and "ZORK1.DAT" in out, out
    out, status = b.run("wc -c < /sys/cpm/B/0/MBASIC.COM")
    assert out == [str(MBASIC_SIZE)], out


@guarded
def test_sd_folder_f_is_a_drive_and_old_b_moves_to_e(b):
    b.run("rm -rf /sd/cpm/B /sd/cpm/E /sd/cpm/F")
    b.run("mkdir -p /sd/cpm/B/0 /sd/cpm/F")
    b.run("echo old > /sd/cpm/B/0/OLD.TXT")
    start = b.uart.size()
    b.send("cpm\r")
    b.wait_for(r"E0>", 20, start=start)
    assert "moved /sd/cpm/B to /sd/cpm/E" in b.uart.text(start), b.uart.text(start)
    cpm(b, "DIR\r", r"OLD\s+TXT", start)
    cpm(b, "F:\r", r"F0>", start)     # F: exists: its folder is on the SD card
    cpm(b, "PIP F:NEW.TXT=E:OLD.TXT\r", r"F0>", start)
    leave(b, start)
    out, status = b.run("ls /sd/cpm/F/0")
    assert out == ["NEW.TXT"], out
    out, status = b.run("ls /sd/cpm")
    assert "B" not in out and "E" in out, out


@guarded
def test_ws_finds_its_overlays_on_c(b):
    start = start_cpm(b)
    cpm(b, "WS\r", r"WordStar", start, timeout=30)
    b.send("\x1d")
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)


@guarded
def test_sc2_and_dbase_start_from_c(b):
    start = start_cpm(b)
    cpm(b, "SC2\r", r"SuperCalc2", start, timeout=30)
    b.send("\x1d")
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)
    start = start_cpm(b)
    cpm(b, "DBASE\r", r"MM/DD/YY", start, timeout=30)
    b.send("\x1d")
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)


@guarded
def test_turbo_starts_from_b(b):
    start = start_cpm(b)
    cpm(b, "TURBO\r", r"TURBO Pascal system", start, timeout=30)
    b.send("\x1d")
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)


@guarded
def test_hitech_c_compiles_on_e(b):
    start = start_cpm(b, [
        "mkdir -p /sd/cpm/E/0",
        "echo '#include <stdio.h>' > /sd/cpm/E/0/HELLO.C",
        "echo 'main() { puts(\"hello c\"); }' >> /sd/cpm/E/0/HELLO.C",
    ])
    cpm(b, "C HELLO.C\r", r"E0>", start, timeout=150)
    cpm(b, "HELLO\r", r"hello c", start, timeout=20)
    leave(b, start)


@guarded
def test_zork_starts_and_quits(b):
    start = start_cpm(b)
    cpm(b, "ZORK1\r", r"West of House", start, timeout=40)   # on D:, its .DAT too
    cpm(b, "QUIT\r", r"affirmative", start)
    cpm(b, "Y\r", r"E0>", start, timeout=20)
    leave(b, start)


@guarded
def test_nsweep_lists_e_and_quits(b):
    start = start_cpm(b, ["mkdir -p /sd/cpm/E/0", "echo hi > /sd/cpm/E/0/T.TXT"])
    cpm(b, "NSWEEP\r", r"Version 2\.07(.|\n)*T\s+\.TXT", start, timeout=20)   # on A:
    cpm(b, "X", r"E0>", start)
    leave(b, start)


@guarded
def test_f83_adds_and_byes(b):
    start = start_cpm(b)
    cpm(b, "F83\r", r"Version 2\.1\.0", start, timeout=20)   # on B:
    cpm(b, "2 3 + .\r", r"5\s+ok", start)
    cpm(b, "BYE\r", r"E0>", start)
    leave(b, start)


@guarded
def test_ladder_shows_its_menu_and_exits(b):
    start = start_cpm(b)
    cpm(b, "LADDER\r", r"E = Exit Ladder", start, timeout=20)   # on D:, LADDER.DAT too
    cpm(b, "E", r"E0>", start)
    leave(b, start)


@guarded
def test_catchum_runs_from_d(b):
    # Started from E: it does not find CATCHUM.DAT (it is not opened with a plain BDOS
    # open), so it runs from D:. It has no quit key: Ctrl-] leaves.
    start = start_cpm(b)
    cpm(b, "D:\r", r"D0>", start)
    cpm(b, "CATCHUM\r", r"GET SET!", start, timeout=20)
    b.send("\x1d")
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)


@guarded
def test_sargon_greets_and_declines(b):
    start = start_cpm(b)
    cpm(b, "SARGON\r", r"CARE FOR A GAME\?", start, timeout=20)   # on D:
    cpm(b, "N", r"ANALYZE A POSITION\?", start)                    # keys, no Enter
    cpm(b, "N", r"E0>", start)
    leave(b, start)


@guarded
def test_sargon_draws_its_pieces_in_blocks(b):
    start = start_cpm(b)
    cpm(b, "SARGON\r", r"CARE FOR A GAME\?", start, timeout=20)
    cpm(b, "Y", r"BLACK\(b\)\?", start)
    cpm(b, "W", r"LOOK AHEAD", start)
    cpm(b, "1", "\u2588".encode().decode("latin-1"), start, timeout=30)
    b.send("\x1d")
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)


@guarded
def test_readme_on_a_is_the_guide(b):
    start = start_cpm(b)
    shown = cpm(b, "TYPE A:README.TXT\r", r"MORE: Help", start)
    assert "CP/M 2.2 on the Ace of Clubs" in shown, shown
    assert "E:  yours, writable" in shown, shown
    leave(b, start)


@guarded
def test_ctrl_c_is_cpms_and_ctrl_close_bracket_leaves(b):
    start = start_cpm(b)
    cpm(b, "\x03", r"E0>", start)       # ^C at the prompt is a warm boot, not a kill
    cpm(b, "DIR B:\r", r"MBASIC\s+COM", start)
    b.send("\x1d")                      # Ctrl-]: out at once
    b.wait_for(PROMPT, 10, start=start + 20)
    b.quiet(0.3)
    out, status = b.run("echo ok")
    assert out == ["ok"] and status == 0, (out, status)


def test_speed_option_usage(b):
    for args in ("-m", "-m 0", "-m 21", "-m x", "-m 2x", "x"):
        out, status = b.run(f"cpm {args}")
        assert out == ["usage: cpm [-m MHZ]"] and status == 2, (args, out, status)


def time_loop(b, args, iterations):
    """Seconds an empty MBASIC FOR loop takes under `cpm args`."""
    start = b.uart.size()
    b.send(f"cpm {args}\r")
    b.wait_for(r"E0>", 20, start=start)
    cpm(b, "MBASIC\r", r"Ok", start, timeout=60)
    before = time.time()
    # "DONE" is printed in two pieces, so the typed line's echo cannot match it.
    cpm(b, f'FOR I=1 TO {iterations}:NEXT:PRINT "DO";"NE"\r', r"DONE", start, timeout=60)
    took = time.time() - before
    cpm(b, "SYSTEM\r", r"E0>", start)
    leave(b, start)
    return took


@guarded
def test_speed_option_slows_the_emulator(b):
    flat = time_loop(b, "", 2000)
    slow = time_loop(b, "-m 1", 2000)
    assert slow > 2 * flat, (flat, slow)
