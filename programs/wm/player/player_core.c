#include "player_core.h"

#include <string.h>
#include <strings.h>

uint8_t pl_segments(char c)
{
    static const uint8_t digit[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
    if (c >= '0' && c <= '9')
        return digit[c - '0'];
    return c == '-' ? 0x40 : 0;
}

void pl_title_window(const char *title, int box_chars, unsigned step, char *out, size_t n)
{
    static const char SEP[] = "   ***   ";
    if (n == 0)
        return;
    size_t len = strlen(title), seplen = sizeof SEP - 1;
    size_t box = box_chars > 0 ? (size_t)box_chars : 0;
    if (box >= n)
        box = n - 1;
    if (len <= (size_t)box_chars) {
        strncpy(out, title, n - 1);
        out[n - 1] = 0;
        return;
    }
    size_t cycle = len + seplen, at = step % cycle;
    for (size_t i = 0; i < box; i++, at = (at + 1) % cycle)
        out[i] = at < len ? title[at] : SEP[at - len];
    out[box] = 0;
}

static bool is_audio(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && dot != name && (strcasecmp(dot + 1, "wav") == 0 || strcasecmp(dot + 1, "mp3") == 0 ||
                           strcasecmp(dot + 1, "mod") == 0 || strcasecmp(dot + 1, "xm") == 0);
}

int pl_playlist(const char **names, int n, const char *cur, const char **out, int max,
                int *cur_index)
{
    int count = 0;
    for (int i = 0; i < n && max > 0; i++) {
        if (!is_audio(names[i]))
            continue;
        // Insertion into the sorted prefix; once full, an entry that sorts
        // after the last one is dropped and otherwise pushes the last out.
        int at = count;
        while (at > 0 && strcasecmp(out[at - 1], names[i]) > 0)
            at--;
        if (at == max)
            continue;
        int last = count < max ? count : max - 1;
        for (int j = last; j > at; j--)
            out[j] = out[j - 1];
        out[at] = names[i];
        if (count < max)
            count++;
    }
    if (cur_index) {
        *cur_index = -1;
        for (int i = 0; i < count; i++)
            if (cur && strcmp(out[i], cur) == 0)
                *cur_index = i;
    }
    return count;
}

bool pl_prev_restarts(uint32_t pos_frames, uint32_t rate)
{
    return pos_frames > 3 * rate;
}

uint32_t pl_x_to_frame(int x, int w, uint32_t frames)
{
    if (w <= 0 || x <= 0)
        return 0;
    if (x >= w)
        x = w - 1;
    return (uint32_t)((uint64_t)x * frames / (uint64_t)w);
}

int pl_frame_to_x(uint32_t frame, int w, uint32_t frames)
{
    if (w <= 1 || frames == 0)
        return 0;
    if (frame >= frames)
        return w - 1;
    return (int)((uint64_t)frame * (uint64_t)(w - 1) / frames);
}
