# Hardware

Ace of Clubs is made of a handful of ready-made modules wired together. The
schematic is a KiCad project in
[`schematic/`](https://github.com/fortuna-computers/ace-of-clubs/tree/master/schematic);
the PDF is
[schematic.pdf](https://github.com/fortuna-computers/ace-of-clubs/blob/master/schematic.pdf).

## Block diagram

```
                      +----------------------------+
   USB keyboard ----->|                            |
   USB mouse   ----->|  Graphics card              |----> VGA monitor
   (via USB hub)      |  (Raspberry Pi Pico 2)      |
                      +--------------+-------------+
                                     | SPI2 + IRQ, BUSY, RESYNC, BEEP
                                     |
 +----------+  UART0  +--------------+---------------+   SPI3   +----------+
 | PC       |<------->|                              |<-------->| microSD  |
 | (CH340,  | "COM"   |   ESP32-S3-DevKitC-1 N16R8   |  + DET   +----------+
 |  USB-C)  |         |   (CPU, Wi-Fi, 16 MB flash,  |
 +----------+         |    8 MB PSRAM)               |   I2C    +----------+
 +----------+  USB    |                              |<-------->| DS1307   |
 | PC debug |<------->|                              |          | + CR2032 |
 | console  | "USB"   +------------------------------+          +----------+
 +----------+            BOOT button (GPIO 0)
```

## Block by block

**ESP32-S3-DevKitC-1 (N16R8).** The computer: two Xtensa cores at 240 MHz,
512 KB of internal RAM, 16 MB of flash and 8 MB of octal PSRAM, and a Wi-Fi radio.
The board has two USB-C ports. **COM** is a CH340 USB-serial bridge to UART0
(GPIO 43 transmits, GPIO 44 receives): it carries the terminal, and `sh` runs on
it. **USB** is the chip's native USB (GPIO 19 and 20): the debug console (log
messages, and the way the board tests drive kshell). The board has its own 3.3 V
regulator and an RGB LED on GPIO 48. The **BOOT** button is on GPIO 0: pressing it
enters [kshell](../user/kshell.md).

**Graphics card.** A Raspberry Pi Pico 2 that makes the VGA picture, reads the USB
keyboard and mouse, and does most of the drawing. See
[Graphics card](graphics-card.md). It is linked to the ESP32 by SPI plus four
signal lines.

**microSD card.** An Adafruit microSD breakout used in SPI mode: card data 0 is
MISO, CMD is MOSI, DAT3 is the chip select. A card-detect switch tells whether a
card is in.

**Real-time clock.** A DS1307 on the I2C bus, with a 32.768 kHz crystal and a
CR2032 coin cell, so the time survives power-off. The clock holds local time.

**USB hub.** An Adafruit 4-port hub breakout (CH334) takes the keyboard and
mouse and connects to the Pico's USB.

**Audio.** A PCM5102 DAC board (3.5 mm jack) and an NS4168 amplifier board
(speaker) are on the schematic for I2S sound. The system has no audio driver yet.

**Power.** The board runs from USB 5 V. A small buck converter module makes 3.3 V
for the peripherals that need their own.

## Pinout

| Signal | GPIO | Notes |
|---|---|---|
| UART0 TX / RX | 43 / 44 | to the CH340 (the terminal). GPIO 44 is shared with the graphics card's own serial line: see the garbling note in [Oddities](../user/oddities.md) |
| USB D- / D+ | 19 / 20 | native USB, the debug console |
| BOOT button | 0 | enters kshell |
| I2C SDA / SCL | 8 / 9 | the DS1307 (0x68) and anything you add |
| SD CLK | 4 | SPI3 |
| SD MISO (DAT0) | 5 | |
| SD MOSI (CMD) | 6 | |
| SD CS (DAT3) | 7 | |
| SD detect | 17 | high when a card is in |
| Card CS | 10 | graphics card link, SPI2 |
| Card MOSI | 11 | |
| Card CLK | 12 | |
| Card MISO | 13 | |
| Card IRQ | 14 | from the card, low: events waiting |
| Card BUSY | 18 | from the card, high: busy |
| Card RESYNC | 21 | to the card, low pulse: resync |
| Card BEEP | 38 | from the card, high: play the bell |
| RGB LED | 48 | on the board |

The pins come from the drivers' sources (`kernel/drivers/`); the schematic is the
reference for the wiring.
