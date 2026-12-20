// chip8_pick: the ROM list shown when chip8 starts without a ROM (task 14.27d). It lists a
// folder's ROMs (titles from chip8.txt), plus a "Tests..." line when the folder has a
// `tests` folder. It draws with the game library; chip8.c runs the chosen ROM.
#ifndef CHIP8_PICK_H
#define CHIP8_PICK_H

#include <stddef.h>

#include "chip8_index.h"

typedef enum { PICK_NONE, PICK_RUN, PICK_QUIT } pick_result;

// Lists dir. False with errno set when it can't be read.
bool pick_open(const char *dir);
void pick_expose(void);             // the next draw repaints everything
void pick_draw(void);               // paints only when something changed
// A key press (GAME_KEY_*). PICK_RUN: path is the chosen ROM and *entry its index line.
pick_result pick_key(int key, char *path, size_t size, const ci_entry **entry);

#endif
