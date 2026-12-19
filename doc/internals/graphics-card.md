# Graphics card

The graphics card is a **separate project**: a 16-color VGA card built on a
Raspberry Pi Pico 2. It has its own documentation, firmware and emulator:
<https://github.com/fortuna-computers/fortuna-graphics-card>. This page is only the
overview of how Ace of Clubs uses it.

## What it does

The card plugs into a monitor and a USB keyboard and mouse (through a hub). It
draws the picture and reads the input, so the computer does not have to. The
computer talks to it over **SPI**, and it has three kinds of use:

- **Terminal mode.** The card is a VT220/xterm-style terminal: what the computer
  sends is text and escape sequences, and the keys typed come back as bytes. This
  is the mode at boot, showing the UART terminal, and the one kshell uses.
- **GUI mode.** The computer sends short binary **commands** (shapes, text,
  images, fonts, windows) and receives **events** (keyboard, mouse, Expose, window
  changes). This is the mode the window manager uses. A single-buffer or
  double-buffer framebuffer is available, and screenshots can be read back.
- **Games mode** (planned).

Commands are a byte for the opcode and its own parameters; multi-byte values are
little endian. Most commands have no reply; the card only sends info answers,
screenshot chunks and events.

## How it is connected

```
   ESP32-S3                        graphics card
   GPIO 10  CS        ------------>
   GPIO 11  MOSI      ------------>
   GPIO 12  CLK       ------------>
   GPIO 13  MISO      <------------
   GPIO 14  IRQ       <------------   low: events waiting
   GPIO 18  BUSY      <------------   high: busy, wait before sending
   GPIO 21  RESYNC    ------------>   low pulse: drop unrun bytes
   GPIO 38  BEEP      <------------   rising edge: one 100 ms beep
```

The link is SPI2 on the ESP32's IO_MUX pins (up to 80 MHz, set lower by default).
The driver ([drv-gpu](drivers/drv-gpu.md)) does full-duplex transfers in 1 KB
chunks, with `BUSY` for flow control and `IRQ` to wait for events, and can
resynchronize the card. The effective speed is about 150 KB/s, which is what limits
drawing.

The clock starts at the one the card advertises in its info answer (1200 kHz
today). The setting `gpu.clock_khz` ([configuration](../user/configuration.md))
overrides it at boot, after the SD card is mounted; kshell's `gpu clock KHZ`
changes it for the current boot. `BUSY` guards the card's command queue, not its
SPI receive FIFO: a clock the card's receiver cannot keep up with loses bytes and
the card's parser falls out of step. `gputest speed` (`/sys/tests/gputest speed`)
sends four full screens and an echo, prints the speed, and exits 0 only when the
echo comes back.

## Who talks to the card

Exactly one owner at a time, by mode:

- At boot and in kshell, the kernel puts the card in terminal mode (`gfx_init`,
  `gpu_terminal_mode`) and the card shows the UART terminal.
- A program that draws opens it with `ace_gpu_open` and writes command bytes
  ([ace/gpu.h](../developer/ace/ace-gpu.md)). The kernel only moves bytes: there
  are no drawing calls in the system interface.
- The **window manager** opens it in GUI mode, owns it, and gives each GUI program
  its windows' events ([GUI development](../developer/gui/README.md)). It can
  lend the card to the program of the focused window (full screen,
  [`wm_fullscreen`](../developer/gui/wm-client.md#full-screen)): it then keeps
  only a plain gpu descriptor, so the card stays out of terminal mode, while
  the program opens the card's events itself; when the program gives it back
  (or exits), the window manager reopens the events, switches back to GUI mode
  and recreates the windows.
- A window made with `double_buffer` has the card's back buffer. A batch that
  ends with the swap command makes the card's command stream wait for the next
  VSync, so the window manager's write to the card can block for up to about
  16 ms at that point (the other windows' drawing waits too).
- When the last gpu descriptor closes (also at exit, a crash or a kill), the card
  goes back to terminal mode.

## Protocol 7: the setup menu and event 12

The setup menu came with protocol 7 (the vendored client in
`sdk/fortuna_client/`, `FC_PROTOCOL_VERSION`, is now 8). Ctrl+F12 opens the card's own setup menu in graphics and
GUI modes (monitor aspect 4:3 or 16:9, keyboard layout); the keys never reach the
computer while it is open. When it closes with a different aspect the card sends
event 12, "aspect ratio changed" (`FC_EV_ASPECT_CHANGED`: the new aspect), after
adapting itself: a 16:9 resolution switches to its 4:3 one and the windows are
gone. The window manager logs it (`the monitor is now 16:9: asking the card`) and
asks for the card's info; if the resolution is no longer 640x480 it redraws
everything. For now the desktop stays 640x480 (tasks 16.46b-c will follow the
aspect). The events and commands are in the card's `protocol.md`.

## Protocol 8: dotted and bevel commands

The card speaks protocol 8 and `sdk/ui` needs it: `ui_draw_focus` sends one dotted
rectangle (0x30, 10 bytes), `ui_draw_bevel` one bevel rectangle (0x31, 11 bytes) and the
tree view's connecting lines one dotted line (0x2F, 10 bytes each), where they used point
lists (4 bytes per dot) and four lines. A focus ring of a 200x20 button goes from about
880 bytes to 10, a bevel from 40 to 11. There is no fallback: a card on protocol 7 goes
out of step on these commands. The card puts the dots of a dotted line on even coordinates
of the window, so a tree whose origin is odd shifts its dots by one pixel (they still line
up with each other). The commands are in the card's `protocol.md`.

The module that carries the bytes between programs and the driver is
[kernel-gfx](modules/kernel-gfx.md).
