// CHIP-8 / SUPER-CHIP / XO-CHIP interpreter. See chip8_cpu.h.
#include "chip8_cpu.h"

#include <stdio.h>
#include <string.h>

#define FONT_SMALL 0x50
#define FONT_BIG   0xA0
#define PROG       0x200

static const uint8_t font_small[80] = {
    0xF0, 0x90, 0x90, 0x90, 0xF0, 0x20, 0x60, 0x20, 0x20, 0x70, 0xF0, 0x10, 0xF0, 0x80, 0xF0,
    0xF0, 0x10, 0xF0, 0x10, 0xF0, 0x90, 0x90, 0xF0, 0x10, 0x10, 0xF0, 0x80, 0xF0, 0x10, 0xF0,
    0xF0, 0x80, 0xF0, 0x90, 0xF0, 0xF0, 0x10, 0x20, 0x40, 0x40, 0xF0, 0x90, 0xF0, 0x90, 0xF0,
    0xF0, 0x90, 0xF0, 0x10, 0xF0, 0xF0, 0x90, 0xF0, 0x90, 0x90, 0xE0, 0x90, 0xE0, 0x90, 0xE0,
    0xF0, 0x80, 0x80, 0x80, 0xF0, 0xE0, 0x90, 0x90, 0x90, 0xE0, 0xF0, 0x80, 0xF0, 0x80, 0xF0,
    0xF0, 0x80, 0xF0, 0x80, 0x80,
};

static const uint8_t font_big[160] = {
    0xFF, 0xFF, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0xFF, 0xFF,  // 0
    0x18, 0x78, 0x78, 0x18, 0x18, 0x18, 0x18, 0x18, 0xFF, 0xFF,  // 1
    0xFF, 0xFF, 0x03, 0x03, 0xFF, 0xFF, 0xC0, 0xC0, 0xFF, 0xFF,  // 2
    0xFF, 0xFF, 0x03, 0x03, 0xFF, 0xFF, 0x03, 0x03, 0xFF, 0xFF,  // 3
    0xC3, 0xC3, 0xC3, 0xC3, 0xFF, 0xFF, 0x03, 0x03, 0x03, 0x03,  // 4
    0xFF, 0xFF, 0xC0, 0xC0, 0xFF, 0xFF, 0x03, 0x03, 0xFF, 0xFF,  // 5
    0xFF, 0xFF, 0xC0, 0xC0, 0xFF, 0xFF, 0xC3, 0xC3, 0xFF, 0xFF,  // 6
    0xFF, 0xFF, 0x03, 0x03, 0x06, 0x0C, 0x18, 0x18, 0x18, 0x18,  // 7
    0xFF, 0xFF, 0xC3, 0xC3, 0xFF, 0xFF, 0xC3, 0xC3, 0xFF, 0xFF,  // 8
    0xFF, 0xFF, 0xC3, 0xC3, 0xFF, 0xFF, 0x03, 0x03, 0xFF, 0xFF,  // 9
    0x7E, 0xFF, 0xC3, 0xC3, 0xC3, 0xFF, 0xFF, 0xC3, 0xC3, 0xC3,  // A
    0xFC, 0xFC, 0xC3, 0xC3, 0xFC, 0xFC, 0xC3, 0xC3, 0xFC, 0xFC,  // B
    0x3C, 0xFF, 0xC3, 0xC0, 0xC0, 0xC0, 0xC0, 0xC3, 0xFF, 0x3C,  // C
    0xFC, 0xFE, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0xFE, 0xFC,  // D
    0xFF, 0xFF, 0xC0, 0xC0, 0xFF, 0xFF, 0xC0, 0xC0, 0xFF, 0xFF,  // E
    0xFF, 0xFF, 0xC0, 0xC0, 0xFF, 0xFF, 0xC0, 0xC0, 0xC0, 0xC0,  // F
};

unsigned ch8_quirks_for(int mode)
{
    switch (mode) {
    case CH8_SCHIP:
        return CH8_Q_CLIP | CH8_Q_SHIFT | CH8_Q_JUMP;
    case CH8_XOCHIP:
        return CH8_Q_MEMORY;
    default:
        return CH8_Q_VFRESET | CH8_Q_MEMORY | CH8_Q_VBLANK | CH8_Q_CLIP;
    }
}

void ch8_init(ch8 *c, int mode, unsigned quirks, uint32_t seed)
{
    memset(c, 0, sizeof *c);
    memcpy(&c->mem[FONT_SMALL], font_small, sizeof font_small);
    memcpy(&c->mem[FONT_BIG], font_big, sizeof font_big);
    c->mode = mode;
    c->quirks = quirks;
    c->rng = seed != 0 ? seed : 0x2545F491u;   // xorshift32 must not start at 0
    c->pc = PROG;
    c->plane = 1;
}

int ch8_load(ch8 *c, const uint8_t *rom, size_t n)
{
    size_t room = (c->mode == CH8_XOCHIP ? 65536 : 4096) - PROG;
    if (n > room)
        return -1;
    memcpy(&c->mem[PROG], rom, n);
    return 0;
}

void ch8_set_keys(ch8 *c, uint16_t keys) { c->keys = keys; }

int ch8_width(const ch8 *c) { return c->mode == CH8_CHIP8 ? CH8_W / 2 : CH8_W; }

static void halt(ch8 *c, const char *why, unsigned op, unsigned at)
{
    c->halted = true;
    snprintf(c->error, sizeof c->error, "%s 0x%04X at 0x%X", why, op, at);
}

static unsigned addr_mask(const ch8 *c) { return c->mode == CH8_XOCHIP ? 0xFFFF : 0xFFF; }

static uint8_t rd(const ch8 *c, unsigned a) { return c->mem[a & addr_mask(c)]; }
static void wr(ch8 *c, unsigned a, uint8_t b) { c->mem[a & addr_mask(c)] = b; }

static unsigned rnd(ch8 *c)
{
    uint32_t x = c->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    c->rng = x;
    return x >> 16;
}

// ---- display ----

static void clear_planes(ch8 *c, unsigned mask)
{
    for (int y = 0; y < CH8_H; y++)
        for (int x = 0; x < CH8_W; x++)
            c->screen[y][x] &= ~mask;
}

// Moves the pixels of the selected planes by (dx, dy) store pixels; the rest of the
// screen stays, and what moves in is off.
static void scroll(ch8 *c, int dx, int dy)
{
    unsigned m = c->plane;
    uint8_t old[CH8_H][CH8_W];
    memcpy(old, c->screen, sizeof old);
    for (int y = 0; y < CH8_H; y++) {
        for (int x = 0; x < CH8_W; x++) {
            int sx = x - dx, sy = y - dy;
            unsigned in = (sx >= 0 && sx < CH8_W && sy >= 0 && sy < CH8_H) ? old[sy][sx] & m : 0;
            c->screen[y][x] = (old[y][x] & ~m) | in;
        }
    }
}

// XORs one logical pixel into the plane bit; true if it was lit (a collision).
static bool toggle(ch8 *c, int lx, int ly, unsigned bit)
{
    int s = c->hires ? 1 : 2;
    bool hit = c->screen[ly * s][lx * s] & bit;
    for (int dy = 0; dy < s; dy++)
        for (int dx = 0; dx < s; dx++)
            c->screen[ly * s + dy][lx * s + dx] ^= bit;
    return hit;
}

// DXYN. Returns the VF value.
static unsigned draw(ch8 *c, unsigned vx, unsigned vy, unsigned n)
{
    int lw = c->hires ? 128 : 64, lh = c->hires ? 64 : 32;
    bool big = n == 0 && c->mode != CH8_CHIP8;
    int w = big ? 16 : 8, rows = big ? 16 : (int)n;
    int x0 = vx % lw, y0 = vy % lh;
    bool clip = c->quirks & CH8_Q_CLIP;
    unsigned addr = c->i;
    int collided_rows = 0;
    bool any = false;
    bool row_hit[16] = { false };
    for (unsigned bit = 1; bit <= 2; bit <<= 1) {
        if (!(c->plane & bit))
            continue;
        for (int r = 0; r < rows; r++) {
            int y = y0 + r;
            bool clipped = false;
            if (y >= lh) {
                if (clip)
                    clipped = true;
                else
                    y %= lh;
            }
            unsigned row = rd(c, addr++);
            if (w == 16)
                row = row << 8 | rd(c, addr++);
            if (clipped) {
                row_hit[r] = true;   // SCHIP counts clipped rows too
                continue;
            }
            for (int col = 0; col < w; col++) {
                if (!(row & (1u << (w - 1 - col))))
                    continue;
                int x = x0 + col;
                if (x >= lw) {
                    if (clip)
                        continue;
                    x %= lw;
                }
                if (toggle(c, x, y, bit)) {
                    any = true;
                    row_hit[r] = true;
                }
            }
        }
    }
    if (c->mode == CH8_SCHIP && c->hires) {
        for (int r = 0; r < rows; r++)
            collided_rows += row_hit[r];
        return collided_rows;
    }
    return any;
}

// ---- instructions ----

// Skips the next instruction: 4 bytes when it is XO-CHIP's F000 NNNN.
static void skip(ch8 *c)
{
    unsigned next = rd(c, c->pc) << 8 | rd(c, c->pc + 1);
    c->pc += (c->mode == CH8_XOCHIP && next == 0xF000) ? 4 : 2;
}

static void set_vf_last(ch8 *c, unsigned x, unsigned val, unsigned vf)
{
    c->v[x] = val;
    c->v[0xF] = vf;   // written last: VX = VF reads the flag
}

static int op_0(ch8 *c, unsigned op)
{
    bool sc = c->mode != CH8_CHIP8;
    bool xo = c->mode == CH8_XOCHIP;
    int s = c->hires ? 1 : 2;
    unsigned n = op & 0xF;
    if ((op & 0xFFF0) == 0x00C0 && sc) {
        scroll(c, 0, (int)n * s);
        return 0;
    }
    if ((op & 0xFFF0) == 0x00D0 && xo) {
        scroll(c, 0, -(int)n * s);
        return 0;
    }
    switch (op) {
    case 0x00E0:
        clear_planes(c, c->plane);
        return 0;
    case 0x00EE:
        if (c->sp == 0) {
            halt(c, "stack underflow:", op, c->pc - 2);
            return 0;
        }
        c->pc = c->stack[--c->sp];
        return 0;
    case 0x00FB:
    case 0x00FC:
        if (sc) {
            scroll(c, (op == 0x00FB ? 4 : -4) * s, 0);
            return 0;
        }
        break;
    case 0x00FD:
        if (sc) {
            c->halted = true;
            return 0;
        }
        break;
    case 0x00FE:
    case 0x00FF:
        if (sc) {
            c->hires = op == 0x00FF;
            clear_planes(c, 3);
            return 0;
        }
        break;
    }
    halt(c, "bad opcode", op, c->pc - 2);
    return 0;
}

static int op_8(ch8 *c, unsigned op)
{
    unsigned x = op >> 8 & 0xF, y = op >> 4 & 0xF;
    unsigned vx = c->v[x], vy = c->v[y];
    bool reset = c->quirks & CH8_Q_VFRESET;
    switch (op & 0xF) {
    case 0x0: c->v[x] = vy; break;
    case 0x1: c->v[x] = vx | vy; if (reset) c->v[0xF] = 0; break;
    case 0x2: c->v[x] = vx & vy; if (reset) c->v[0xF] = 0; break;
    case 0x3: c->v[x] = vx ^ vy; if (reset) c->v[0xF] = 0; break;
    case 0x4: set_vf_last(c, x, (vx + vy) & 0xFF, vx + vy > 0xFF); break;
    case 0x5: set_vf_last(c, x, (vx - vy) & 0xFF, vx >= vy); break;
    case 0x7: set_vf_last(c, x, (vy - vx) & 0xFF, vy >= vx); break;
    case 0x6:
    case 0xE: {
        unsigned src = (c->quirks & CH8_Q_SHIFT) ? vx : vy;
        if ((op & 0xF) == 6)
            set_vf_last(c, x, src >> 1, src & 1);
        else
            set_vf_last(c, x, (src << 1) & 0xFF, src >> 7);
        break;
    }
    default:
        halt(c, "bad opcode", op, c->pc - 2);
    }
    return 0;
}

static int op_e(ch8 *c, unsigned op)
{
    unsigned k = c->v[op >> 8 & 0xF] & 0xF;
    bool held = c->keys >> k & 1;
    if ((op & 0xFF) == 0x9E) {
        if (held)
            skip(c);
    } else if ((op & 0xFF) == 0xA1) {
        if (!held)
            skip(c);
    } else {
        halt(c, "bad opcode", op, c->pc - 2);
    }
    return 0;
}

static int op_f(ch8 *c, unsigned op)
{
    unsigned x = op >> 8 & 0xF;
    bool sc = c->mode != CH8_CHIP8;
    bool xo = c->mode == CH8_XOCHIP;
    unsigned nn = op & 0xFF;
    if (xo && op == 0xF000) {
        c->i = rd(c, c->pc) << 8 | rd(c, c->pc + 1);
        c->pc += 2;
        return 0;
    }
    if (xo && nn == 0x01) {
        c->plane = x & 3;
        return 0;
    }
    if (xo && op == 0xF002) {
        for (int k = 0; k < 16; k++)
            c->pattern[k] = rd(c, c->i + k);
        return 0;
    }
    switch (nn) {
    case 0x07: c->v[x] = c->dt; return 0;
    case 0x0A:
        c->waiting = true;
        c->wait_reg = x;
        c->keys_prev = c->keys;   // a key already held counts: its release ends the wait
        return 0;
    case 0x15: c->dt = c->v[x]; return 0;
    case 0x18: c->st = c->v[x]; return 0;
    case 0x1E: c->i += c->v[x]; return 0;
    case 0x29: c->i = FONT_SMALL + 5 * (c->v[x] & 0xF); return 0;
    case 0x30:
        if (sc) {
            c->i = FONT_BIG + 10 * (c->v[x] & 0xF);
            return 0;
        }
        break;
    case 0x33:
        wr(c, c->i, c->v[x] / 100);
        wr(c, c->i + 1, c->v[x] / 10 % 10);
        wr(c, c->i + 2, c->v[x] % 10);
        return 0;
    case 0x3A:
        if (xo) {
            c->pitch = c->v[x];
            return 0;
        }
        break;
    case 0x55:
    case 0x65:
        for (unsigned k = 0; k <= x; k++) {
            if (nn == 0x55)
                wr(c, c->i + k, c->v[k]);
            else
                c->v[k] = rd(c, c->i + k);
        }
        if (c->quirks & CH8_Q_MEMORY)
            c->i += x + 1;
        return 0;
    case 0x75:
    case 0x85:
        if (sc) {
            unsigned count = xo ? 16 : 8;
            for (unsigned k = 0; k <= x && k < count; k++) {
                if (nn == 0x75)
                    c->flags[k] = c->v[k];
                else
                    c->v[k] = c->flags[k];
            }
            return 0;
        }
        break;
    }
    halt(c, "bad opcode", op, c->pc - 2);
    return 0;
}

static int op_5(ch8 *c, unsigned op)
{
    unsigned x = op >> 8 & 0xF, y = op >> 4 & 0xF;
    unsigned sub = op & 0xF;
    if (sub == 0) {
        if (c->v[x] == c->v[y])
            skip(c);
    } else if (c->mode == CH8_XOCHIP && (sub == 2 || sub == 3)) {
        // Registers VX..VY, in that order (reversed when X > Y); I is unchanged.
        int step = x <= y ? 1 : -1;
        unsigned count = (x <= y ? y - x : x - y) + 1;
        for (unsigned k = 0; k < count; k++) {
            unsigned r = x + step * (int)k;
            if (sub == 2)
                wr(c, c->i + k, c->v[r]);
            else
                c->v[r] = rd(c, c->i + k);
        }
    } else {
        halt(c, "bad opcode", op, c->pc - 2);
    }
    return 0;
}

int ch8_step(ch8 *c)
{
    if (c->halted)
        return 1;
    if (c->waiting) {
        // FX0A completes when a key pressed since it began is released.
        c->keys_prev |= c->keys;
        unsigned released = c->keys_prev & ~c->keys;
        if (released == 0)
            return 1;
        unsigned k = 0;
        while (!(released >> k & 1))
            k++;
        c->v[c->wait_reg] = k;
        c->waiting = false;
        c->keys_prev = 0;
        return 0;
    }
    unsigned op = rd(c, c->pc) << 8 | rd(c, c->pc + 1);
    c->pc += 2;
    unsigned x = op >> 8 & 0xF, y = op >> 4 & 0xF, nn = op & 0xFF, nnn = op & 0xFFF;
    switch (op >> 12) {
    case 0x0: return op_0(c, op);
    case 0x1: c->pc = nnn; return 0;
    case 0x2:
        if (c->sp >= 16) {
            halt(c, "stack overflow:", op, c->pc - 2);
            return 0;
        }
        c->stack[c->sp++] = c->pc;
        c->pc = nnn;
        return 0;
    case 0x3: if (c->v[x] == nn) skip(c); return 0;
    case 0x4: if (c->v[x] != nn) skip(c); return 0;
    case 0x5: return op_5(c, op);
    case 0x6: c->v[x] = nn; return 0;
    case 0x7: c->v[x] += nn; return 0;
    case 0x8: return op_8(c, op);
    case 0x9:
        if ((op & 0xF) != 0) {
            halt(c, "bad opcode", op, c->pc - 2);
            return 0;
        }
        if (c->v[x] != c->v[y])
            skip(c);
        return 0;
    case 0xA: c->i = nnn; return 0;
    case 0xB:
        c->pc = (nnn + ((c->quirks & CH8_Q_JUMP) ? c->v[x] : c->v[0])) & 0xFFFF;
        return 0;
    case 0xC: c->v[x] = rnd(c) & nn; return 0;
    case 0xD: {
        unsigned vf = draw(c, c->v[x], c->v[y], op & 0xF);
        c->v[0xF] = vf;
        return (c->quirks & CH8_Q_VBLANK) ? 1 : 0;
    }
    case 0xE: return op_e(c, op);
    default:  return op_f(c, op);
    }
}

void ch8_frame(ch8 *c, int ipf)
{
    for (int k = 0; k < ipf && !c->halted; k++)
        if (ch8_step(c))
            break;
    if (c->dt > 0)
        c->dt--;
    if (c->st > 0)
        c->st--;
}
