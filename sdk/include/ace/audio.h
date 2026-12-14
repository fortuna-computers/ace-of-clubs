// Ace of Clubs: sound. The kernel mixes every source (beep, and later the
// synthesizer and PCM streams) into one output, so programs never fight over it.
// Every call returns -1 and sets errno on failure.
#pragma once

// Plays the system beep (880 Hz, 100 ms) and returns at once. A beep requested
// while one plays starts it over. The master volume applies.
// ENODEV: there is no audio (the mixer did not start at boot).
int ace_beep(void);
