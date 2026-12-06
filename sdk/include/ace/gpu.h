// Ace of Clubs: the graphics card. Drawing calls come with the card's
// protocol module (task 9.0.1); for now only getting the text screen back.
#pragma once

// Put the card back in terminal mode, whatever mode a program left it in
// (as boot and kshell do). Text sent in the first 100 ms is lost.
// EIO: no card, or it does not answer.
int ace_gpu_terminal_mode(void);
