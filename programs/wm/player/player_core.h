// player's pure parts (11.10c1): 7-segment digits, the scrolling title, the
// folder playlist and the seek bar's arithmetic. No ui and no system calls,
// so they are tested on the host.
#ifndef PLAYER_CORE_H
#define PLAYER_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The 7 segments (bit 0 a ... bit 6 g; a top, b top right, c bottom right,
// d bottom, e bottom left, f top left, g middle) lit for c: '0'-'9', '-'
// (g only); anything else (' ') is dark.
uint8_t pl_segments(char c);

// The visible slice of a scrolling title: box_chars wide, at step. A title
// that fits is returned as is; a longer one scrolls left one character per
// step, with "   ***   " between repeats. Bytes, not characters: the caller
// passes ASCII.
void pl_title_window(const char *title, int box_chars, unsigned step, char *out, size_t n);

// Folder playlist: the .wav, .mp3, .mod and .xm names (extension and order compared without
// case) of names[0..n), sorted, in out (at most max; the first max in
// order). Returns how many; *cur_index (may be NULL) is where cur is in
// out, or -1.
int pl_playlist(const char **names, int n, const char *cur, const char **out, int max,
                int *cur_index);

// Prev rule: restart the track when more than 3 s have played, else go to
// the previous one.
bool pl_prev_restarts(uint32_t pos_frames, uint32_t rate);

// Seek bar of width w: x (clamped to [0, w)) to a frame, and a frame to the
// x of the thumb.
uint32_t pl_x_to_frame(int x, int w, uint32_t frames);
int pl_frame_to_x(uint32_t frame, int w, uint32_t frames);

#endif
