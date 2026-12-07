// Ace of Clubs: the graphics card. Programs draw by writing command bytes
// built with the card's client library (<fortuna_client.h>: fc_line(),
// fc_text()...) to a gpu fd, and read the card's events (keyboard, mouse,
// echo, info; Expose and the like in GUI mode) from one, parsing them with
// fc_parser_feed(). See sdk/README.md, "Graphics".
#pragma once

#define ACE_GPU_EVENTS 1   // this fd reads the card's events (one at a time)

// Opens the graphics card: write() sends command bytes (built with
// <fortuna_client.h>), whole; read() on an ACE_GPU_EVENTS fd returns whole
// events (feed them to fc_parser_feed). The card goes back to terminal mode
// when the last gpu fd closes. -1 and errno: EBUSY (another fd reads
// events), ENODEV (no card answered), EINVAL (unknown flags), EMFILE.
int ace_gpu_open(int flags);

// Put the card back in terminal mode, whatever mode a program left it in
// (as boot and kshell do). Text sent in the first 100 ms is lost.
// EBUSY: a gpu fd is open (closing the last one does this anyway).
// EIO: no card, or it does not answer.
int ace_gpu_terminal_mode(void);
