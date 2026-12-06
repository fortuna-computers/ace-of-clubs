# GUI

Built-in application. See [design.md](../../design.md) for the overview.

- A separate application in the style of X on Linux, with a Windows-style API for programs.
- The graphics card does much of the drawing (see [drivers](../kernel/drivers.md)).
- The final goal is to boot straight into the GUI, which the kernel starts as an application.
- In GUI mode, keyboard and mouse events arrive over SPI and go straight to the GUI (see [terminal](../kernel/terminal.md)).

## Open questions

- [ ] Window manager, message model and controls.
