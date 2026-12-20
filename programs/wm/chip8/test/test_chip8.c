// Host tests of the CHIP-8 core (task 14.27b): chip8_cpu.c. Hand-made programs per
// opcode family and quirk, then the test-suite ROMs against ASCII snapshots.
// Arguments: the folder of the ROMs (programs/chip8) and of the snapshots.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../chip8_cpu.h"

static ch8 c;

#define PROG(...) ((const uint16_t[]){ __VA_ARGS__ })
#define COUNT(...) (sizeof((const uint16_t[]){ __VA_ARGS__ }) / sizeof(uint16_t))
#define LOAD(mode, quirks, ...) load((mode), (quirks), PROG(__VA_ARGS__), COUNT(__VA_ARGS__))
#define RUN(mode, quirks, ...) start((mode), (quirks), PROG(__VA_ARGS__), COUNT(__VA_ARGS__))

// Loads the words at 0x200 (big endian) into a fresh machine, runs them all.
static void load(int mode, unsigned quirks, const uint16_t *w, size_t n)
{
    ch8_init(&c, mode, quirks, 1);
    for (size_t k = 0; k < n; k++) {
        c.mem[0x200 + 2 * k] = w[k] >> 8;
        c.mem[0x201 + 2 * k] = w[k] & 0xFF;
    }
}

static void start(int mode, unsigned quirks, const uint16_t *w, size_t n)
{
    load(mode, quirks, w, n);
    for (size_t k = 0; k < n && !c.halted; k++)
        ch8_step(&c);
}

static void steps(int n)
{
    while (n-- > 0)
        ch8_step(&c);
}

static bool lit(int x, int y) { return c.screen[y][x] != 0; }

static void test_arithmetic(void)
{
    RUN(CH8_CHIP8, 0, 0x6005, 0x7003, 0x61FF, 0x8014);   // V0 = 8, V1 = 255, V0 += V1
    assert(c.v[0] == 7 && c.v[0xF] == 1);
    RUN(CH8_CHIP8, 0, 0x6005, 0x6103, 0x8015);
    assert(c.v[0] == 2 && c.v[0xF] == 1);                 // no borrow
    RUN(CH8_CHIP8, 0, 0x6003, 0x6105, 0x8015);
    assert(c.v[0] == 0xFE && c.v[0xF] == 0);
    RUN(CH8_CHIP8, 0, 0x6003, 0x6105, 0x8017);
    assert(c.v[0] == 2 && c.v[0xF] == 1);
    // VF is written last: VF = VF + 1 gives the carry, not the sum
    RUN(CH8_CHIP8, 0, 0x6FFF, 0x6001, 0x8F04);
    assert(c.v[0xF] == 1 && c.v[0] == 1);
    RUN(CH8_CHIP8, 0, 0x6FFF, 0x6001, 0x80F4);
    assert(c.v[0] == 0 && c.v[0xF] == 1);
    RUN(CH8_CHIP8, 0, 0x60F0, 0x610F, 0x8011, 0x6AF0, 0x6B3C, 0x8AB2, 0x6C0F, 0x6D55, 0x8CD3);
    assert(c.v[0] == 0xFF && c.v[0xA] == 0x30 && c.v[0xC] == 0x5A);
}

static void test_vfreset(void)
{
    RUN(CH8_CHIP8, CH8_Q_VFRESET, 0x6F01, 0x8011);
    assert(c.v[0xF] == 0);
    RUN(CH8_CHIP8, 0, 0x6F01, 0x8011);
    assert(c.v[0xF] == 1);
}

static void test_shift(void)
{
    RUN(CH8_CHIP8, 0, 0x6005, 0x6103, 0x8016);            // VY -> VX
    assert(c.v[0] == 1 && c.v[0xF] == 1);
    RUN(CH8_SCHIP, CH8_Q_SHIFT, 0x6005, 0x6103, 0x8016);  // VX in place
    assert(c.v[0] == 2 && c.v[0xF] == 1);
    RUN(CH8_CHIP8, 0, 0x6000, 0x6181, 0x801E);
    assert(c.v[0] == 2 && c.v[0xF] == 1);
    RUN(CH8_SCHIP, CH8_Q_SHIFT, 0x6081, 0x6100, 0x801E);
    assert(c.v[0] == 2 && c.v[0xF] == 1);
}

static void test_flow(void)
{
    RUN(CH8_CHIP8, 0, 0x6005, 0x3005, 0x6101, 0x6201);      // skip taken
    assert(c.v[1] == 0 && c.v[2] == 1);
    RUN(CH8_CHIP8, 0, 0x6005, 0x4005, 0x6101, 0x6201);
    assert(c.v[1] == 1);
    RUN(CH8_CHIP8, 0, 0x6005, 0x6105, 0x5010, 0x6201, 0x6301);
    assert(c.v[2] == 0 && c.v[3] == 1);
    RUN(CH8_CHIP8, 0, 0x6005, 0x6106, 0x9010, 0x6201, 0x6301);
    assert(c.v[2] == 0 && c.v[3] == 1);
    // call / return
    RUN(CH8_CHIP8, 0, 0x2208, 0x6101, 0x1210, 0, 0x6007, 0x00EE);
    assert(c.v[0] == 7 && c.v[1] == 1 && c.sp == 0);
    // jump with V0 and with the BXNN quirk
    RUN(CH8_CHIP8, 0, 0x6004, 0xB204);
    assert(c.pc == 0x208);
    RUN(CH8_SCHIP, CH8_Q_JUMP, 0x6104, 0xB100);   // X = 1: 0x100 + V1
    assert(c.pc == 0x104);
}

static void test_stack_errors(void)
{
    RUN(CH8_CHIP8, 0, 0x2200);            // call itself forever
    steps(20);
    assert(c.halted && strstr(c.error, "stack overflow") && c.sp == 16);
    RUN(CH8_CHIP8, 0, 0x00EE);
    assert(c.halted && strstr(c.error, "underflow"));
    RUN(CH8_CHIP8, 0, 0x5AB1);
    assert(c.halted && strcmp(c.error, "bad opcode 0x5AB1 at 0x200") == 0);
    RUN(CH8_CHIP8, 0, 0x00FD);            // SCHIP opcode in chip8 mode
    assert(c.halted && c.error[0] != '\0');
    RUN(CH8_SCHIP, 0, 0x00FD);            // exit: halted, no error
    assert(c.halted && c.error[0] == '\0');
}

static void test_memory(void)
{
    RUN(CH8_CHIP8, 0, 0x6EFE, 0xA300, 0xFE33);   // BCD of 254
    assert(c.mem[0x300] == 2 && c.mem[0x301] == 5 && c.mem[0x302] == 4);
    RUN(CH8_CHIP8, CH8_Q_MEMORY, 0x6001, 0x6102, 0x6203, 0xA300, 0xF255, 0xF265);
    assert(c.mem[0x300] == 1 && c.mem[0x302] == 3 && c.i == 0x306);
    RUN(CH8_CHIP8, 0, 0x6001, 0xA300, 0xF055, 0xF065);
    assert(c.i == 0x300);
    RUN(CH8_CHIP8, 0, 0xA300, 0x6005, 0xF01E);
    assert(c.i == 0x305);
    RUN(CH8_CHIP8, 0, 0x600A, 0xF029);
    assert(c.i == 0x50 + 50);
    RUN(CH8_SCHIP, 0, 0x6003, 0xF030);
    assert(c.i == 0xA0 + 30);
    // flags: 8 in schip, 16 in xochip
    RUN(CH8_SCHIP, 0, 0x6001, 0x6102, 0x6A09, 0xFA75, 0x6000, 0x6100, 0x6A00, 0xFA85);
    assert(c.v[0] == 1 && c.v[1] == 2 && c.v[0xA] == 0);
    RUN(CH8_XOCHIP, 0, 0x6A09, 0xFA75, 0x6A00, 0xFA85);
    assert(c.v[0xA] == 9);
}

static void test_random_and_timers(void)
{
    RUN(CH8_CHIP8, 0, 0xC00F, 0xC10F);
    assert(c.v[0] <= 15 && c.v[1] <= 15);
    RUN(CH8_CHIP8, 0, 0x6003, 0xF015, 0xF118, 0xF207);
    ch8_frame(&c, 0);
    assert(c.dt == 2 && c.st == 0);
    ch8_frame(&c, 0);
    ch8_frame(&c, 0);
    ch8_frame(&c, 0);
    assert(c.dt == 0);
}

static void test_draw_collision(void)
{
    // a 1-row sprite 0xC0 at (0,0), drawn twice (XOR erases it)
    LOAD(CH8_CHIP8, 0, 0xA300, 0xD001);
    c.mem[0x300] = 0xC0;
    steps(2);
    assert(lit(0, 0) && lit(2, 0) && lit(1, 0) && !lit(4, 0));   // 2x2 blocks in the store
    assert(c.v[0xF] == 0);
    c.pc = 0x202;
    steps(1);
    assert(!lit(0, 0) && c.v[0xF] == 1);
    // the display wait ends the frame
    ch8_init(&c, CH8_CHIP8, CH8_Q_VBLANK, 1);
    c.mem[0x200] = 0xD0; c.mem[0x201] = 0x01;
    assert(ch8_step(&c) == 1);
}

static void test_clip_wrap(void)
{
    LOAD(CH8_CHIP8, CH8_Q_CLIP, 0x603C, 0xA300, 0xD011);   // x = 60: 8 bits cross 64
    c.mem[0x300] = 0xFF;
    steps(3);
    assert(lit(120, 0) && lit(127, 0) && !lit(0, 0));   // logical 60..63 only
    LOAD(CH8_CHIP8, 0, 0x603C, 0xA300, 0xD011);
    c.mem[0x300] = 0xFF;
    steps(3);
    assert(lit(120, 0) && lit(0, 0) && lit(6, 0) && !lit(8, 0));   // wraps to 0..3
    // the start position wraps even with clipping
    LOAD(CH8_CHIP8, CH8_Q_CLIP, 0x6141, 0xA300, 0xD101);
    c.mem[0x300] = 0x80;
    steps(3);
    assert(lit(2, 0));
}

static void test_hires_lores(void)
{
    LOAD(CH8_SCHIP, 0, 0x00FF, 0xA300, 0xD011, 0x00FF);
    c.mem[0x300] = 0x80;
    steps(3);
    assert(lit(0, 0) && !lit(1, 0) && !lit(0, 1));      // one pixel in hires
    steps(1);                                            // 00FF again: clears
    assert(!lit(0, 0) && c.hires);
    RUN(CH8_SCHIP, 0, 0x00FF, 0x00FE);
    assert(!c.hires);
    // DXY0: 16x16 in lores too (schip), collision rows in hires
    LOAD(CH8_SCHIP, CH8_Q_CLIP, 0xA300, 0xD000);
    for (int k = 0; k < 32; k++)
        c.mem[0x300 + k] = 0xFF;
    steps(2);
    assert(lit(0, 0) && lit(31, 31) && !lit(32, 0));
    LOAD(CH8_SCHIP, CH8_Q_CLIP, 0x00FF, 0xA300, 0xD001, 0xD001);
    c.mem[0x300] = 0x80;
    steps(4);
    assert(c.v[0xF] == 1);
    // SCHIP counts rows that collide or are clipped: sprite of 4 rows at y = 62
    LOAD(CH8_SCHIP, CH8_Q_CLIP, 0x00FF, 0x613E, 0xA300, 0xD014);
    for (int k = 0; k < 4; k++)
        c.mem[0x300 + k] = 0x80;
    steps(4);
    assert(c.v[0xF] == 2);                               // rows 64 and 65 were clipped
}

static void test_scroll(void)
{
    ch8_init(&c, CH8_SCHIP, 0, 1);
    c.hires = true;
    c.screen[0][8] = 1;
    c.mem[0x200] = 0x00; c.mem[0x201] = 0xC3;     // down 3
    c.mem[0x202] = 0x00; c.mem[0x203] = 0xFB;     // right 4
    c.mem[0x204] = 0x00; c.mem[0x205] = 0xFC;     // left 4
    steps(1);
    assert(lit(8, 3) && !lit(8, 0));
    steps(1);
    assert(lit(12, 3));
    steps(1);
    assert(lit(8, 3));
    // lores: N logical rows are 2N store rows
    ch8_init(&c, CH8_SCHIP, 0, 1);
    c.screen[0][0] = c.screen[0][1] = c.screen[1][0] = c.screen[1][1] = 1;
    c.mem[0x200] = 0x00; c.mem[0x201] = 0xC1;
    steps(1);
    assert(lit(0, 2) && lit(1, 3) && !lit(0, 0) && !lit(0, 1));
    // scroll up is XO-CHIP only
    ch8_init(&c, CH8_XOCHIP, 0, 1);
    c.hires = true;
    c.screen[5][0] = 1;
    c.mem[0x200] = 0x00; c.mem[0x201] = 0xD2;
    steps(1);
    assert(lit(0, 3) && !lit(0, 5));
}

static void test_xochip_planes(void)
{
    ch8_init(&c, CH8_XOCHIP, 0, 1);
    uint16_t w[] = { 0xF201, 0xA300, 0xD001, 0xF101, 0xD001, 0xF301, 0xA310, 0xD001 };
    for (size_t k = 0; k < 8; k++) {
        c.mem[0x200 + 2 * k] = w[k] >> 8;
        c.mem[0x201 + 2 * k] = w[k] & 0xFF;
    }
    c.mem[0x300] = 0x80;
    c.mem[0x310] = 0x80;     // plane 1 byte
    c.mem[0x311] = 0x40;     // plane 2 byte (x = 1)
    steps(3);
    assert(c.screen[0][0] == 2);              // plane 2 only
    steps(2);
    assert(c.screen[0][0] == 3);              // plane 1 added
    steps(3);
    assert(c.screen[0][0] == 2 && c.screen[0][2] == 2);   // XOR: plane 1 off; plane 2's 0x40 at x = 1
    // a clear touches the selected planes only
    ch8_init(&c, CH8_XOCHIP, 0, 1);
    c.screen[0][0] = 3;
    c.mem[0x200] = 0xF1; c.mem[0x201] = 0x01;
    c.mem[0x202] = 0x00; c.mem[0x203] = 0xE0;
    steps(2);
    assert(c.screen[0][0] == 2);
}

static void test_xochip_ops(void)
{
    // F000 NNNN loads a 16-bit I and is skipped as a whole
    LOAD(CH8_XOCHIP, 0, 0xF000, 0x1234);
    steps(1);
    assert(c.i == 0x1234 && c.pc == 0x204);
    LOAD(CH8_XOCHIP, 0, 0x6000, 0x3000, 0xF000, 0x1234, 0x6101);
    steps(3);
    assert(c.i == 0 && c.v[1] == 1);
    // 5XY2 / 5XY3 store and load a range, in either order, I unchanged
    RUN(CH8_XOCHIP, 0, 0x6011, 0x6122, 0x6233, 0xA300, 0x5022, 0x5203);
    assert(c.mem[0x300] == 0x11 && c.mem[0x302] == 0x33 && c.i == 0x300);
    RUN(CH8_XOCHIP, 0, 0x6011, 0x6122, 0xA300, 0x5102, 0x6000, 0x6100, 0x5103);
    assert(c.mem[0x300] == 0x22 && c.mem[0x301] == 0x11 && c.v[1] == 0x22 && c.v[0] == 0x11);
    // pattern and pitch
    ch8_init(&c, CH8_XOCHIP, 0, 1);
    for (int k = 0; k < 16; k++)
        c.mem[0x300 + k] = k + 1;
    c.i = 0x300;
    c.v[3] = 77;
    c.mem[0x200] = 0xF0; c.mem[0x201] = 0x02;
    c.mem[0x202] = 0xF3; c.mem[0x203] = 0x3A;
    steps(2);
    assert(c.pattern[0] == 1 && c.pattern[15] == 16 && c.pitch == 77);
    // not in the other modes
    RUN(CH8_SCHIP, 0, 0xF201);
    assert(c.halted);
    // ROM size limits
    ch8_init(&c, CH8_CHIP8, 0, 1);
    static uint8_t big[65536];
    assert(ch8_load(&c, big, 4096 - 512) == 0 && ch8_load(&c, big, 4096 - 511) == -1);
    ch8_init(&c, CH8_XOCHIP, 0, 1);
    assert(ch8_load(&c, big, 65536 - 512) == 0 && ch8_load(&c, big, 65536 - 511) == -1);
}

static void test_wait_key(void)
{
    RUN(CH8_CHIP8, 0, 0xF30A, 0x6101);
    assert(c.waiting && c.v[1] == 0);
    ch8_set_keys(&c, 1 << 5);                // pressed: still waiting
    steps(3);
    assert(c.waiting);
    ch8_set_keys(&c, 0);                     // released: done
    steps(2);
    assert(!c.waiting && c.v[3] == 5 && c.v[1] == 1);
    // a key already held when FX0A runs counts: its release ends the wait
    ch8_init(&c, CH8_CHIP8, 0, 1);
    c.mem[0x200] = 0xF3; c.mem[0x201] = 0x0A;
    ch8_set_keys(&c, 1 << 2);
    steps(1);
    ch8_set_keys(&c, 0);
    steps(1);
    assert(!c.waiting && c.v[3] == 2);
    // skips on keys
    ch8_init(&c, CH8_CHIP8, 0, 1);
    c.v[0] = 3;
    c.mem[0x200] = 0xE0; c.mem[0x201] = 0x9E;
    ch8_set_keys(&c, 1 << 3);
    steps(1);
    assert(c.pc == 0x204);
    ch8_init(&c, CH8_CHIP8, 0, 1);
    c.mem[0x200] = 0xE0; c.mem[0x201] = 0xA1;
    steps(1);
    assert(c.pc == 0x204);
}

static void test_frame(void)
{
    ch8_init(&c, CH8_CHIP8, CH8_Q_VBLANK, 1);
    c.mem[0x200] = 0xD0; c.mem[0x201] = 0x01;     // DXYN loops: 1 per frame
    c.mem[0x202] = 0x12; c.mem[0x203] = 0x00;
    ch8_frame(&c, 100);
    assert(c.pc == 0x202);
    ch8_init(&c, CH8_CHIP8, 0, 1);
    c.mem[0x200] = 0x12; c.mem[0x201] = 0x00;
    ch8_frame(&c, 5);
    assert(c.pc == 0x200);
    assert(ch8_quirks_for(CH8_SCHIP) == (CH8_Q_CLIP | CH8_Q_SHIFT | CH8_Q_JUMP));
    assert(ch8_width(&c) == 64);
    ch8_init(&c, CH8_XOCHIP, 0, 1);
    assert(ch8_width(&c) == 128);
}

// ---- test-suite ROMs ----

static const char *rom_dir, *snap_dir;

static void render(char *out, size_t cap)
{
    size_t n = 0;
    int step = c.mode == CH8_CHIP8 ? 2 : 1;      // chip8: every second store pixel
    for (int y = 0; y < CH8_H; y += step) {
        for (int x = 0; x < CH8_W; x += step) {
            unsigned p = c.screen[y][x];
            out[n++] = c.mode == CH8_XOCHIP ? (char)('0' + p) : (p ? '#' : '.');
            if (c.mode == CH8_XOCHIP && p == 0)
                out[n - 1] = '.';
        }
        out[n++] = '\n';
    }
    assert(n < cap);
    out[n] = '\0';
}

// Runs a ROM headless and compares the screen with snap/<name>-<mode>.txt. A missing
// snapshot is written and the test fails: check it by eye, then run again.
static void rom_snapshot(const char *rom, int mode, int poke, int frames, int ipf, const char *tag)
{
    char path[512];
    snprintf(path, sizeof path, "%s/tests/%s", rom_dir, rom);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "chip8: cannot open %s\n", path);
        exit(1);
    }
    static uint8_t data[65536];
    size_t n = fread(data, 1, sizeof data, f);
    fclose(f);
    ch8_init(&c, mode, ch8_quirks_for(mode), 12345);
    assert(ch8_load(&c, data, n) == 0);
    if (poke)
        c.mem[0x1FF] = poke;
    for (int k = 0; k < frames; k++)
        ch8_frame(&c, ipf);
    if (c.halted) {
        fprintf(stderr, "chip8: %s (%s) halted: %s\n", rom, tag, c.error);
        exit(1);
    }
    static char got[CH8_W * (CH8_H + 1) + 1], want[CH8_W * (CH8_H + 1) + 1];
    render(got, sizeof got);
    snprintf(path, sizeof path, "%s/%.*s-%s.txt", snap_dir, (int)(strlen(rom) - 4), rom, tag);
    f = fopen(path, "r");
    if (f == NULL) {
        f = fopen(path, "w");
        assert(f != NULL);
        fputs(got, f);
        fclose(f);
        fprintf(stderr, "chip8: wrote %s: check it by eye, then run again\n", path);
        exit(1);
    }
    size_t m = fread(want, 1, sizeof want - 1, f);
    fclose(f);
    want[m] = '\0';
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "chip8: %s differs from %s:\n%s", rom, path, got);
        exit(1);
    }
}

static void test_suite(void)
{
    static const char *const names[] = { "chip8", "schip", "xochip" };
    static const int modes[] = { CH8_CHIP8, CH8_SCHIP, CH8_XOCHIP };
    for (int m = 0; m < 3; m++) {
        rom_snapshot("1-chip8-logo.ch8", modes[m], 0, 100, 500, names[m]);
        rom_snapshot("2-ibm-logo.ch8", modes[m], 0, 100, 500, names[m]);
        rom_snapshot("3-corax-plus.ch8", modes[m], 0, 200, 500, names[m]);
        rom_snapshot("4-flags.ch8", modes[m], 0, 300, 500, names[m]);
        rom_snapshot("5-quirks.ch8", modes[m], m + 1, 600, 500, names[m]);
    }
    rom_snapshot("8-scrolling.ch8", CH8_SCHIP, 2, 300, 500, "schip");
    rom_snapshot("8-scrolling.ch8", CH8_XOCHIP, 3, 300, 500, "xochip");
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_chip8 ROM_DIR SNAP_DIR\n");
        return 2;
    }
    rom_dir = argv[1];
    snap_dir = argv[2];
    test_arithmetic();
    test_vfreset();
    test_shift();
    test_flow();
    test_stack_errors();
    test_memory();
    test_random_and_timers();
    test_draw_collision();
    test_clip_wrap();
    test_hires_lores();
    test_scroll();
    test_xochip_planes();
    test_xochip_ops();
    test_wait_key();
    test_frame();
    test_suite();
    printf("test_chip8: ok\n");
    return 0;
}
