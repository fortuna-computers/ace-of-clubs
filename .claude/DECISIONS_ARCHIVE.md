# Decisions: archive

Superseded entries, kept for history. Not read by sessions.

- **2026-12-03, `doc/` folder.** Kept `doc/` instead of the agreement's `docs/`. Why: avoid churn; CLAUDE.md notes the mapping. *Superseded 2026-12-06: see Repository layout.*
- **2026-12-03, Kernel module layout.** Each kernel module is an ESP-IDF component in `kernel/<module>/` (public headers in `include/`); built-in apps will go in `src/apps/<app>/`; `main/` only boots. Why: the build enforces module boundaries through `REQUIRES`. *Superseded 2026-12-04 (single component, header layout).*
- **2026-12-03, User manual.** User documentation lives in the top-level `manual/`, apart from the design docs in `doc/`. Why: different readers. *Superseded 2026-12-05: see Feature list.*
- **2026-12-05, Virtual TTYs for kshell.** *Superseded 2026-12-06: the kshell rewrite (13.1) removed `TTY_KSHELL` and `tty_show`; there is one TTY.* kshell gets its own TTY (`TTY_KSHELL`); the UART shows one TTY at a time (`tty_show`), like Linux's virtual consoles. Keys go to the shown TTY; the hidden TTY's writes wait (in 100 ms steps for processes, so they can be killed). Rejected: suspending every task (deadlocks on locks they hold), a TTY lock by process ancestry. Temporary: the kshell rewrite (milestone 13) makes it fully independent.
