# IPC

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for processes to talk to each other. Leaning toward message queues, built on FreeRTOS queues.

## Open questions

- [ ] Mechanisms beyond queues (pipes, shared memory, signals), naming, and whether GUI messages use it.
