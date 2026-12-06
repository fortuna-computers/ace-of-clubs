# IPC

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for processes to talk to each other. Pipes (task 2.4, [open files](files.md)) and `kill()` signals exist; the next mechanism is roadmap task 6.3, leaning toward message queues built on FreeRTOS queues. The GUI's client ↔ window-manager link (9.0.3) builds on it.

## Open questions

- [ ] Mechanisms beyond queues (pipes, shared memory, signals), naming, and whether GUI messages use it.
