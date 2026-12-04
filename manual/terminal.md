# The serial terminal

During early development you use Ace of Clubs through a serial terminal: a
terminal program on another computer, connected over USB.

## Connecting

Plug a USB cable into the DevKit's port marked **UART** (not the one marked
USB). Then open a terminal program at **115200 baud, 8N1**, for example:

    picocom -b 115200 /dev/ttyUSB0

From the firmware folder (`src/`), `make serial` does the same and finds
the port for you. To leave picocom, press **Ctrl-A** then **Ctrl-X**.

When the computer starts, it clears the screen and starts
[kshell](kshell.md), which shows its prompt.

## Typing a line

What you type is shown as you type it. Nothing is sent to the program until
you press **Enter**, so you can fix mistakes first:

| Key | What it does |
| --- | --- |
| Enter | Sends the line. |
| Backspace | Erases the last character. |
| Ctrl-U | Erases the whole line. |

A line holds up to 255 characters; past that, the terminal beeps and
ignores further characters until you erase some or press Enter.

Arrow keys, function keys and other special keys do nothing for now (kshell
adds its own history on Up and Down). Only
plain ASCII characters and Tab are accepted: accented letters and other
non-ASCII characters are ignored.

## Troubleshooting

- **A few lines of garbage appear when the board resets.** That is the
  chip's boot ROM talking; the computer clears the screen right after.
- **Nothing appears when you type.** Check that you used the UART port and
  115200 baud. The port marked USB carries debug messages, not the terminal.
