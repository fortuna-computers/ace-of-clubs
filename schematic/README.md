# Schematic

KiCad (10) project files for the Ace of Clubs hardware.

## Project libraries

`sym-lib-table` and `fp-lib-table` load these for any KiCad project in this folder:

- `Espressif.kicad_sym`: the `ESP32-S3-DevKitC` symbol.
- `Espressif.pretty/`: its footprint.

Both are copied from Espressif's KiCad library (https://github.com/espressif/kicad-libraries),
licensed CC-BY-SA 4.0 with the KiCad library design exception. The symbol's footprint link was
changed from `PCM_Espressif:` to `Espressif:` to match the nickname used here.
Our board is a DevKitC-1 style clone: check the pin labels against the real board.

## Modules on the board

Most parts in the schematic stand for ready-made modules, not bare chips. The symbols show
the module's signals only; each module carries its own decoupling capacitors.

- `U1` ESP32-S3-N16R8 DevKitC-1 clone. Two USB-C ports: "COM" (CH340 bridge to UART0,
  GPIO 43/44) and "USB" (native USB, GPIO 19/20). Own 3.3 V LDO (AMS1117), RGB LED on GPIO 48.
- `A1` Raspberry Pi Pico 2: the graphics card (VGA, keyboard and mouse), the computer's terminal.
- `J4`, `J5` Lonely Binary TinkerBlock I2S Audio Dev Kit: PCM5102 DAC board
  (header GND 3V3 BCK DIN LRCK XSMT, 3.5 mm jack) and NS4168 amp board
  (header GND 3V3 LRCLK BCLK DIN CTRL, speaker). The kit's PDM mic is not used.
- `J3` Adafruit microSD breakout "SPI or SDIO" (header 3V GND CLK SO SI CS DAT1 DAT2 DET).
- `U2` Adafruit 4-port USB hub breakout (CH334): USBHOST header (GND D- D+ 5V) and
  PORT1–4 headers (GND D- D+ 5V each), plus a USB-C upstream jack.
- `J2` "PICO USB": the Pico's USB data, taken from its TP2 (D-) and TP3 (D+) pads
  (the KiCad Pico symbol has no pins for them).
- `U3` DS1307 is a bare chip with its 32.768 kHz crystal and CR2032 cell; `C3` is its decoupling capacitor.
- `U11` is a mini buck (switching) converter module, 5 V to 3.3 V, with its own input and output capacitors. It is drawn with the LD1117S12 symbol (no 3.3 V version in the library); the part is a 3.3 V regulator.
