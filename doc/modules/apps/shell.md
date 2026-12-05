# Shell

Built-in application. See [design.md](../../design.md) for the overview.

- It talks only to the kernel [terminal](../kernel/terminal.md), never to the UART directly, so it runs unchanged everywhere.
- Typing a program's name looks in the current directory first, then in the directories listed in a PATH variable (as in DOS; Unix skips the current directory).
- Roadmap: [kshell](../kernel/kshell.md) first, then a full shell on the serial terminal, then the same shell in an xterm-like GUI window.

## Open questions

- [ ] Default PATH (e.g. including `/rom`) and where environment variables are stored.
- [ ] Name of the full shell.
