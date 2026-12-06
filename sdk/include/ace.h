// Ace of Clubs: the system's own calls for programs, beyond standard C.
// Every name here is in the kernel's symbol table (sdk/symbols.txt).
//
// Conventions (DECISIONS 2026-12-05, "<ace.h>"):
// - Every Ace of Clubs call starts with ace_, so it can't clash with a
//   program's own names and stands out from standard C.
// - This header holds the core; each other area gets its own header,
//   <ace/AREA.h> (<ace/gpu.h>...), which a program includes when it uses it.
#pragma once

#include <stddef.h>

// The ABI version this header describes. It goes up when calls are added
// (never removed or changed), so code can test it with #if. A program that
// uses a call the running kernel lacks is refused by the loader, naming it.
#define ACE_API_VERSION 1

// Like malloc, but in the chip's internal RAM: faster than PSRAM, but small
// and shared with the system. Returns NULL when it runs low (the system keeps
// a reserve); fall back to malloc if the speed is not essential. Release the
// block with free(); realloc() keeps it in internal RAM.
void *ace_malloc_fast(size_t size);

// Enter kshell, the kernel's monitor (as the BOOT button does): the
// computer freezes, the caller with it, and kshell takes the terminal on a
// screen of its own. Its `exit` brings this screen back and everything goes
// on where it stopped. The caller may run on briefly before the freeze takes
// hold. If kshell is running already, nothing happens.
void ace_kshell(void);
