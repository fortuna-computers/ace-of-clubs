# Terminal and input

Part of the kernel. See [design.md](../../design.md) for the overview.

- The kernel provides an abstract terminal, like a Linux TTY. At first it is UART0 (the DevKit's "UART" USB port, `make serial`); debug logs go elsewhere, to the native USB console (`make monitor`); later it can be a virtual console (Alt+F1 / Alt+F2) or an xterm-like GUI window.
- Input depends on the video mode: in serial terminal mode it is bytes on UART RX; in GUI mode, keyboard and mouse events arrive over SPI and go straight to the GUI application; in games mode (tentative) they go straight to the game.

Related: [kshell](kshell.md) and [shell](../apps/shell.md) (both talk to the terminal), [drivers](drivers.md) (graphics card), [GUI](../apps/gui.md).
