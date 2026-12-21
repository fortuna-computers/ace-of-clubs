# Test failures

Run 2026-12-21 at commit 8a3352da (TEST session).

## Host and examples
- `make test`: passed (1 test ran, the rest up to date; teal-check, refs and build checks passed).
- `make examples-test` (with `source load-esp32.sh`): 34 C, 30 Lua, 3 Teal checked, 0 failed.
  Without the toolchain loaded the C blocks are skipped (0 C checked).

## Board battery
First full run: 2080 passed, 9 failed, 3 skipped in 2082 s. Test mode turned off at the end.

Rerun once of the five files with failures (`audio git git_net telnetd ssh`): 120 passed, 1 failed.

| Test | First run | Rerun | Verdict |
|---|---|---|---|
| audio.t:59, :60 | `wait-file /sd/var/speaker off` timed out after 10 s; `cat` mismatch | passed | flake |
| git.t:9 `git init a` | board rebooted: `gputest faulted: StoreProhibited ... address 0x00000000` | passed | flake, but a kernel fault (see below) |
| test_git_net.py `test_clone_depth_1` | output garbled, ended in "Illegal instruction" | passed | flake |
| test_ssh.py (3 tests) | timeout/mismatch: "Host key verification failed", known_hosts line for 192.168.4.30:2222 changed | passed | flake (state-dependent known_hosts) |
| telnetd.t:57 `sleep 6 \| telnet ...` | timeout 40 s; `telnet: Not enough space` | passed | flake |
| telnetd.t:60 `telnet ... \| grep -c 'too many sessions'` | timeout 40 s; `grep: Not enough space` | mismatch: expected 1, got `sh: grep: Not enough space` (exit 126) | **real failure**, reproduced twice |

## Notes
- **telnetd.t:60, real failure**: both runs fail with "Not enough space" when the shell starts `grep`, so the board is short of memory late in the battery (the known 16.52 issue, see STATUS "Low memory late in a battery"). Not a logic error in telnetd; the memory problem is what the test hits.
- **git.t:9 kernel fault**: the first run had a `gputest` StoreProhibited at address 0 that rebooted the board. The rerun passed, so it counts as a flake, but it is a kernel-level fault and matches the "Git memory corruption" note in STATUS. Worth a look if it returns.
- **test_ssh.py**: the three failures are all about the board's known_hosts state after an earlier test changed the key; they pass on a clean rerun.
- Other warnings in the first run (not failures): programs.t, ramdisk.t and sshd.t left processes; ftpwin, httpd, ide, ui, wifi and test_kshell changed settings (these are the battery's own warnings).
- Skips: test_destructive.py (needs `--destructive`), test_gemini.py test_success and test_ssh.py test_unknown_key_answered_no (the board does not reach this PC at 192.168.4.30).
