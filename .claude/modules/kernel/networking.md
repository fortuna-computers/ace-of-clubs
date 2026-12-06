# Networking

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for Wi-Fi networking, built on ESP-IDF's lwIP stack and its BSD sockets API.

Related: [drivers](drivers.md) (Wi-Fi).

Roadmap: milestone 8 in `.claude/TASKS.md` (order decided 2026-12-06, DECISIONS). Assumes `poll()` (6.4) and config storage (7) are done.

Notes for the design:
- lwIP sockets are ESP-IDF VFS fds, so a socket file kind can wrap one much like `file_vfs.c` does. ESP-IDF's `select()` sees only VFS fds; our `poll()` (6.4) covers pipes, TTY and queues, and must take sockets too.
- Wi-Fi + lwIP take roughly 50-100 KB of internal RAM (not PSRAM); measure when 8.1 lands.
- mbedTLS ships with ESP-IDF: TLS (8.11) needs no new dependency, but it costs memory.

## Open questions

- [ ] API for programs (8.8): which calls, where they live in the SDK, how a socket fd fits the file kinds.
- [ ] How the kernel exposes Wi-Fi control to the `wifi` command (8.2), and where credentials are stored (on top of 7).
