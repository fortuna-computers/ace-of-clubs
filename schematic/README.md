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
