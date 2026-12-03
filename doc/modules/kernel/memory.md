# Memory

Part of the kernel. See [design.md](../../design.md) for the overview.

- Internal RAM (\~512 KB, fast) holds the OS, drivers and task stacks. The 8 MB PSRAM holds programs and their data.
- malloc and free go through the OS API, so each allocation belongs to a process.
- Programs also get a fast allocator for internal RAM. It returns an error when that RAM runs out; the program decides whether to fall back to malloc.
- Protection: the S3 cannot isolate processes. The OS trusts programs, but catches CPU faults in a program and kills only that process instead of rebooting. Stack guards and heap checks may be added later.

Related: [processes](processes.md).

## Open questions

- [ ] How to hook ESP-IDF's panic handling so a crashing process is killed instead of rebooting the chip.
- [ ] Name of the fast allocator.
