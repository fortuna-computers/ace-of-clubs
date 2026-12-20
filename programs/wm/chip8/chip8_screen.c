// The CHIP-8 front end's screen diff. See chip8_screen.h.
#include "chip8_screen.h"

#include <string.h>

#include "chip8_cpu.h"

ch8s_layout ch8s_layout_for(int mode)
{
    if (mode == CH8_CHIP8)
        return (ch8s_layout){ 64, 32, 2, 5, 0, 30 };       // 320x160
    return (ch8s_layout){ 128, 64, 1, 2, 32, 46 };         // 256x128
}

void ch8s_forget(ch8s_state *s)
{
    memset(s->last, 0xFF, sizeof s->last);
    memset(s->prev, 0xFF, sizeof s->prev);
    memset(s->before, 0, sizeof s->before);
}

void ch8s_persist(ch8s_state *s, uint8_t *out, const uint8_t *cur, size_t n)
{
    if (n > sizeof s->before)
        n = sizeof s->before;
    for (size_t i = 0; i < n; i++) {
        out[i] = cur[i] | s->before[i];
        s->before[i] = cur[i];
    }
}

int ch8s_diff(ch8s_state *s, const uint8_t *cur, int pitch, const ch8s_layout *l,
              const uint8_t colors[4], ch8s_rect_fn rect, void *user)
{
    int calls = 0;
    for (int y = 0; y < l->h; y++) {
        const uint8_t *src = cur + (size_t)y * l->step * pitch;
        uint8_t *last = s->last + y * l->w, *prev = s->prev + y * l->w;
        int x = 0;
        while (x < l->w) {
            uint8_t c = colors[src[x * l->step] & 3];
            if (c == last[x] && c == prev[x]) {
                x++;
                continue;
            }
            int e = x + 1;
            while (e < l->w && colors[src[e * l->step] & 3] == c && (c != last[e] || c != prev[e]))
                e++;
            rect(l->ox + x * l->scale, l->oy + y * l->scale, (e - x) * l->scale, l->scale, c, user);
            calls++;
            x = e;
        }
        for (x = 0; x < l->w; x++) {      // remember this row only after it was compared
            prev[x] = last[x];
            last[x] = colors[src[x * l->step] & 3];
        }
    }
    return calls;
}
