# Plan: CHIP-8 core (14.27b)

## Goal

The interpreter for CHIP-8, SUPER-CHIP and XO-CHIP as pure C (no `game.h`, no I/O),
in `programs/wm/chip8/`, host-tested against Timendus's test-suite ROMs. No program
yet: 14.27c adds the front end and the `main`. After 14.27a.

## Decisions

modules/apps/chip8.md "CHIP-8 emulator (14.27)". What the code needs beyond it:

```c
// chip8_cpu.h
enum { CH8_CHIP8, CH8_SCHIP, CH8_XOCHIP };
enum {                       // quirk bits (Timendus's names)
    CH8_Q_VFRESET = 1,       // 8XY1/2/3 set VF to 0
    CH8_Q_MEMORY  = 2,       // FX55/FX65 leave I = I + X + 1
    CH8_Q_VBLANK  = 4,       // DXYN ends the frame's instructions (display wait)
    CH8_Q_CLIP    = 8,       // sprites clip at the edges (else wrap)
    CH8_Q_SHIFT   = 16,      // 8XY6/8XYE shift VX in place (else VY into VX)
    CH8_Q_JUMP    = 32,      // BNNN is BXNN: jump to XNN + VX (else NNN + V0)
};
#define CH8_W 128
#define CH8_H 64
typedef struct {
    uint8_t mem[65536];      // 4 KB used outside xochip
    uint8_t v[16], dt, st, sp, plane, pitch;
    uint16_t pc, i, stack[16];
    uint8_t screen[CH8_H][CH8_W];  // per pixel: bit 0 plane 1, bit 1 plane 2
    bool hires, halted, waiting;   // waiting: FX0A
    uint8_t wait_reg, pattern[16], flags[16];
    uint16_t keys, keys_prev;      // bit k = key k held
    int mode; unsigned quirks; uint32_t rng;
    char error[64];                // why halted, e.g. "bad opcode 0x5AB1 at 0x2F4"
} ch8;
unsigned ch8_quirks_for(int mode);
void ch8_init(ch8 *c, int mode, unsigned quirks, uint32_t seed);
int  ch8_load(ch8 *c, const uint8_t *rom, size_t n);  // -1 EFBIG past mem
void ch8_set_keys(ch8 *c, uint16_t keys);
void ch8_frame(ch8 *c, int ipf);  // up to ipf steps, then timers -1
int  ch8_step(ch8 *c);            // one instruction; 1 = frame must end (vblank)
int  ch8_width(const ch8 *c);     // logical width: 64 in chip8 mode, else 128 (see 3)
```

1. Memory: fonts at 0x50 (small, 5 bytes x 16) and 0xA0 (big, 10 bytes x 16, hex
   0-F as SCHIP 1.1 and XO-CHIP), program at 0x200; ROM size limit 4096 - 512 outside
   xochip, 65536 - 512 in it.
2. Opcodes: all of CHIP-8; SCHIP 00CN, 00FB, 00FC, 00FD (halt, no error), 00FE, 00FF,
   DXY0 (16x16, in lores too in schip/xochip), FX30, FX75/FX85 (8 flags in schip, 16 in
   xochip; kept in `flags`, not saved to a file); XO-CHIP 00DN, 5XY2, 5XY3, F000 NNNN,
   FN01 (plane), F002 (pattern from I), FX3A (pitch), and the plane-aware DXYN /
   scrolls / clear. An unknown opcode halts with `error` set; the front end shows it.
3. Screen: always stored 128x64. In lores, each logical pixel is drawn as a 2x2 block,
   so the front end never needs to know about lores: in schip/xochip it draws the
   store at x2 (256x128); in chip8 mode (`ch8_width` 64) it reads every second store
   pixel (64x32) and draws them at x5 (320x160). A lores scroll moves
   by 2 store pixels per logical pixel (`00CN` in lores scrolls N logical rows;
   Octo's behavior; check with the scrolling test).
4. Collision VF: CHIP-8 1 if any pixel turned off; SCHIP hires DXYN in schip mode: the
   number of rows that collided or were clipped (SCHIP 1.1); XO-CHIP: 1/0.
5. Timers count down in `ch8_frame` after the steps; `st > 0` is the buzzer.
   `CH8_Q_VBLANK`: `ch8_step` returns 1 after a DXYN, and `ch8_frame` stops there.
6. FX0A waits for a key's **release** (the VIP's behavior): `waiting` until a key held
   in `keys_prev` is not held in `keys`.
7. Randomness: xorshift32 from `seed` (the front end seeds from the clock; tests a
   constant).
8. The quirk sets (`ch8_quirks_for`): chip8 = VFRESET|MEMORY|VBLANK|CLIP;
   schip = CLIP|SHIFT|JUMP; xochip = MEMORY.

## Steps

1. `programs/wm/chip8/chip8_cpu.h/.c` as above. Every folder of `programs/wm/` builds
   as a program, so add a stub `chip8.c` whose `main` prints `chip8: not yet` and
   exits 1 (14.27c replaces it).
2. Host test `programs/wm/chip8/test/test_chip8.c` (in `test/host.mk`, like
   `test_snake`): per opcode family small hand-made programs (arithmetic and VF order:
   VF written last; BCD; FX1E; skips over the 4-byte F000 in xochip; call/return; stack
   overflow halts with an error); every quirk on and off; FX0A release; DXYN XOR and
   collision, clip and wrap; hires/lores switch clears; 00CN/00FB/00FC in both
   resolutions; XO-CHIP planes (FN01 selects which planes DXYN and 00E0 touch; DXYN
   with plane 3 reads 2N bytes).
3. Test-suite ROMs (`../programs/chip8/tests/` from 14.27a): run headless with a fixed
   seed for enough frames to finish (e.g. 200) and compare the screen with an ASCII
   snapshot in `programs/wm/chip8/test/snap/<rom>-<mode>.txt` (`#` lit, `.` off; for
   xochip the digit of the plane bits). ROMs: chip8 logo, IBM logo, corax+, flags in
   all three modes; quirks with the platform preselected (the suite reads 1/2/3 from
   memory 0x1FF; poke it after `ch8_load`) in all three; scrolling with its preselect
   in schip and xochip. A helper writes a missing snapshot and fails, so the first run
   creates them: **check each one by eye** against the suite's README (every test
   shows its OK/check mark; any cross is a bug to fix, not a snapshot to keep).
4. Module file `modules/apps/chip8.md`: write the Code map (create it in this commit).

## Tests

Steps 2 and 3 (`make test`). No board test yet (14.27c).

## Docs

None yet (14.27c writes `doc/user/apps/gui/chip8.md`).

## Open

- The SCHIP lores DXY0 width (8 or 16 wide) and the collision count differ between
  SCHIP 1.0, 1.1 and "modern": follow what the quirks test expects for "SUPER-CHIP
  modern"; note any choice in the commit.
