// The CHIP-8 front end's screen diff (task 14.27c): pure, no game library. Turns the
// core's screen into filled rectangles, only where the picture is not already on the card.
#ifndef CHIP8_SCREEN_H
#define CHIP8_SCREEN_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;       // logical pixels shown (64x32 or 128x64)
    int step;       // store pixels per shown pixel (2 in CHIP-8 mode: the store is doubled)
    int scale;      // screen pixels per shown pixel
    int ox, oy;     // screen position of the picture
} ch8s_layout;

// The layout of a mode (CH8_CHIP8, CH8_SCHIP, CH8_XOCHIP) in the 320x240 game area.
ch8s_layout ch8s_layout_for(int mode);

// What the card holds: the last two frames, because after a swap the hidden buffer may
// hold either the last frame or the one before (the library does not say which).
typedef struct {
    uint8_t last[64 * 128], prev[64 * 128];   // a color per shown pixel; 0xFF unknown
    uint8_t before[64 * 128];                 // the core's screen of the previous frame (persistence)
} ch8s_state;

void ch8s_forget(ch8s_state *s);              // the next diff draws everything (start, EXPOSE, reset)

// Persistence (18.10.2): CHIP-8 draws by XOR, so a moving sprite is erased and redrawn and blinks.
// Writes to `out` (n bytes) the plane-wise OR of `cur` and the previous frame's screen, then
// remembers `cur`: a pixel turned off stays lit for one more frame. Feed `out` to ch8s_diff.
void ch8s_persist(ch8s_state *s, uint8_t *out, const uint8_t *cur, size_t n);

typedef void (*ch8s_rect_fn)(int x, int y, int w, int h, uint8_t color, void *user);

// cur: the core's screen (rows of `pitch` bytes, a plane bit mask per pixel); colors[p & 3]
// is the card color of pixel value p. Calls rect for each horizontal run of one color whose
// pixel differs from either remembered frame, then remembers this frame. Returns the calls.
int ch8s_diff(ch8s_state *s, const uint8_t *cur, int pitch, const ch8s_layout *l,
              const uint8_t colors[4], ch8s_rect_fn rect, void *user);

#endif
