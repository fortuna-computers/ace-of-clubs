"""Timing records of the board runner: the .tsv file and the `time:` summary (16.66a).

A record is a dict: file, line, phase ("test", "health" or "setup"), type, run,
prompt (seconds), retypes, command. Pure functions, no board needed.
"""

import re
import statistics

SLEEP = re.compile(r"\bsleep\s+([0-9]+(?:\.[0-9]+)?)")


def write_tsv(path, records):
    """One line per command typed: file line phase type run prompt retypes command (ms)."""
    with open(path, "w", encoding="utf-8") as f:
        f.write("file\tline\tphase\ttype\trun\tprompt\tretypes\tcommand\n")
        for r in records:
            f.write("\t".join([
                r["file"], str(r["line"] or "-"), r["phase"],
                str(round(r["type"] * 1000)), str(round(r["run"] * 1000)),
                str(round(r["prompt"] * 1000)), str(r["retypes"]),
                r["command"].replace("\t", " ").replace("\n", " ")]) + "\n")


def program_of(command):
    """The first word of a command (of its first segment that is not a `cd`); `lua /sd/tests/bt.lua X` counts as `bt.lua X`,
    `lua -e` as `lua -e`, any other `lua FILE` as `lua`."""
    segments = [x.split() for x in re.split(r"[;|&]+", command)]
    segments = [w for w in segments if w]
    # `cd ../b; git pull` is a git command: skip leading cd segments.
    words = next((w for w in segments if w[0] != "cd"), segments[0] if segments else [])
    if not words:
        return "(empty)"
    if words[0] == "lua" and len(words) > 1:
        if words[1] == "-e":
            return "lua -e"
        if words[1].endswith("/bt.lua"):
            rest = words[2:]
            if rest[:1] == ["-t"]:   # the timeout option: `-t 90 wait-file ...`
                rest = rest[2:]
            return "bt.lua " + rest[0] if rest else "bt.lua"
    return words[0]


def summary(records, wall, boot_seconds, py_outside):
    """The `time:` block as a list of lines. `wall` is the run's wall time,
    `py_outside` the seconds spent inside test_*.py tests but outside board.run."""
    tests = [r for r in records if r["phase"] == "test"]
    health = [r for r in records if r["phase"] == "health"]
    setup = [r for r in records if r["phase"] == "setup"]

    def total(rs, key):
        return sum(r[key] for r in rs)

    def all_of(rs):
        return total(rs, "type") + total(rs, "run") + total(rs, "prompt")

    typing, running, prompt = (total(tests, k) for k in ("type", "run", "prompt"))
    rest = wall - (typing + running + prompt + py_outside + boot_seconds
                   + all_of(health) + all_of(setup))
    out = [f"time: {wall:.0f} s wall, {len(records)} commands typed",
           f"  typing {typing:.0f} s, running {running:.0f} s, prompt {prompt:.0f} s,"
           f" in test_*.py outside run {py_outside:.0f} s",
           f"  boots {boot_seconds:.0f} s, health checks {all_of(health):.0f} s,"
           f" setup/sync {all_of(setup):.0f} s, rest {rest:.0f} s"]
    if tests:
        out.append("  slowest commands (run):")
        for r in sorted(tests, key=lambda r: r["run"], reverse=True)[:10]:
            cmd = r["command"] if len(r["command"]) <= 60 else r["command"][:57] + "..."
            out.append(f"    {r['file']}:{r['line'] or '-'} {r['run']:.1f} s  {cmd}")
        by = {}
        for r in tests:
            by.setdefault(program_of(r["command"]), []).append(r["run"])
        out.append("  by program (count, total, median):")
        top = sorted(by.items(), key=lambda kv: sum(kv[1]), reverse=True)[:15]
        for name, runs in top:
            out.append(f"    {name:<28} {len(runs):>4} {sum(runs):>6.0f} s {statistics.median(runs):>5.2f} s")
        sleeps = sum(float(m.group(1)) for r in tests for m in SLEEP.finditer(r["command"]))
        share = 100 * sleeps / running if running else 0
        out.append(f"  fixed sleeps in the commands: {sleeps:.0f} s ({share:.0f}% of the run time)")
    return out
