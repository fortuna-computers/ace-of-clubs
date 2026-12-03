# kshell (kernel shell)

Part of the kernel. See [design.md](../../design.md) for the overview.

- kshell is built into the kernel and is the first thing built.
- It starts as a simple monitor (e.g. showing memory) and grows into a tool for inspecting the kernel (e.g. listing processes).
- It works from any [terminal](terminal.md) and keeps working if the shell or GUI crash.
- During early development the computer boots to kshell on the serial terminal (UART).

Related: [shell](../apps/shell.md) (the full shell that follows kshell).
