// Ace of Clubs: the system's own calls for programs, beyond standard C.
// Every name here is in the kernel's symbol table (kernel/loader/symbols.txt).
#pragma once

#include <stddef.h>

// Like malloc, but in the chip's internal RAM: faster than PSRAM, but small
// and shared with the system. Returns NULL when it runs low (the system keeps
// a reserve); fall back to malloc if the speed is not essential. Release the
// block with free(); realloc() keeps it in internal RAM.
void *malloc_fast(size_t size);

// Hand the terminal to kshell, the kernel's monitor (as the BOOT button
// does): it starts on a screen of its own, and its `exit` brings this one
// back. Returns at once; the caller's next write to the terminal waits
// until kshell exits. If kshell is running already, nothing happens.
void ace_kshell(void);
