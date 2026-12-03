# Processes and threads

Part of the kernel. See [design.md](../../design.md) for the overview.

- FreeRTOS only has tasks, so the OS adds processes: a process table where each process owns its resources (files, memory, windows, sockets) and one or more threads.
- Each thread is a FreeRTOS task. Ending a thread stops only that task.
- Programs are ELF files loaded by Espressif's elf\_loader. They are standard C: main() gets argc/argv and returns an exit code.
- When a process ends, the OS stops its threads and frees everything it held, as Linux does.

Related: [memory](memory.md) (per-process allocations), [syscalls](syscalls.md) (symbol resolution at load time).
