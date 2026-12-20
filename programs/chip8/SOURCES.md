# CHIP-8 ROMs: sources and licenses

The programs in this folder run in the `chip8` emulator. The extension says the platform:
`.ch8` CHIP-8, `.sc8` SUPER-CHIP, `.xo8` XO-CHIP. The test suite is in `tests/`.

## Classic games

No license; shared as public domain since the 1990s. Copied from the "CHIP-8 Program Pack"
(Revival Studios, 2011), as mirrored at https://github.com/kripod/chip8-roms (`games/`).
All are CHIP-8, with the usual speed and quirks (COSMAC VIP).

| File | Title | Author | Year |
|---|---|---|---|
| `pong.ch8` | Pong 1.1 | Paul Vervalin | 1990 |
| `space-invaders.ch8` | Space Invaders | David Winter | not stated |
| `tetris.ch8` | Tetris | Fran Dachille | 1991 |
| `brix.ch8` | Brix | Andreas Gustafsson | 1990 |
| `blinky.ch8` | Blinky (Pac-Man) | Hans Christian Egeberg | 1991 |

The pack's notes: Pong "uses keys 7 and 4 to move the left player and / and * to move the
right player" (keys of the original keypad labels); Space Invaders: 5 shoots and starts a
game, 4 and 6 move.

## Homebrew games

From John Earnest's chip8Archive (https://github.com/JohnEarnest/chip8Archive, `roms/`).
Its Readme puts every program of the archive under Creative Commons 0 ("No Rights
Reserved"), https://creativecommons.org/share-your-work/public-domain/cc0/. Speeds are the
archive's `tickrate` (instructions per 60 Hz frame) from its `programs.json`; only Skyward asks
for a quirk (load/store leaves I unchanged); the other four ask for none.

| File | Title | Author | Released | Platform | Tickrate | License |
|---|---|---|---|---|---|---|
| `br8kout.ch8` | Br8kout | SharpenedSpoon | 2014-09-01 | CHIP-8 | 7 | CC0 |
| `sweetcopter.sc8` | Sw8 Copter | John Earnest | 2014-09-02 | SUPER-CHIP | 100 | CC0 |
| `chipcross.sc8` | Chipcross | buffi | 2018-10-15 | SUPER-CHIP | 20 | CC0 |
| `civiliz8n.xo8` | Civiliz8n | tann | 2016-09-26 | XO-CHIP | 100 | CC0 |
| `skyward.xo8` | Skyward | tann and Jackie Kircher | 2016-11-01 | XO-CHIP | 1000 (`loadStoreQuirks` on) | CC0 |

## Test suite

`tests/*.ch8`: Timendus's chip8-test-suite v4.3, https://github.com/Timendus/chip8-test-suite
(`bin/`), license GNU GPL v3 (the file `tests/LICENSE`). Only the unmodified binaries are
shipped; the source is in the repository above. File 3 was renamed from `3-corax+.ch8`.

| File | Test |
|---|---|
| `1-chip8-logo.ch8` | CHIP-8 logo (basic drawing and jumps) |
| `2-ibm-logo.ch8` | IBM logo |
| `3-corax-plus.ch8` | Corax+ opcode test |
| `4-flags.ch8` | VF flag test |
| `5-quirks.ch8` | Quirks test (asks the platform at start: CHIP-8, SUPER-CHIP or XO-CHIP) |
| `6-keypad.ch8` | Keypad test |
| `7-beep.ch8` | Beep test |
| `8-scrolling.ch8` | SUPER-CHIP scrolling test |
