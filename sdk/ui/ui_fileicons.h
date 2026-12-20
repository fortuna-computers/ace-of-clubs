// ui_fileicons.h: the file manager's icons (a drive, a folder, a file and a program),
// 16x16 images kept in card slots owned by the program.
#ifndef UI_FILEICONS_H
#define UI_FILEICONS_H

#include <stdbool.h>

#include "open_util.h"

// Allocate the slots (first call) and upload both images. Call again on
// UI_LOST (the card forgot them). 0, or -1 and errno.
int ui_fileicons_upload(void);
// The slots; -1 until ui_fileicons_upload worked.
int ui_fileicon_drive(void);
int ui_fileicon_folder(void);
int ui_fileicon_file(void);   // a plain file
int ui_fileicon_exec(void);   // a program
int ui_fileicon_home(void);   // a house
int ui_fileicon_ram(void);    // a memory chip (the RAM drive, /tmp)

// A file's kind, for its icon: the page of the plain file with a glyph inside.
typedef enum { UI_FILE_TEXT, UI_FILE_BINARY, UI_FILE_IMAGE, UI_FILE_DOCUMENT, UI_FILE_AUDIO,
               UI_FILE_STORY, UI_FILE_ROM, UI_FILE_PROGRAM, UI_FILE_KINDS } ui_file_kind;
// The slot of a kind's icon; -1 until ui_fileicons_upload worked, or for a bad kind.
int ui_fileicon_type(ui_file_kind kind);

// The kind of a file from its name alone (no file reads while listing): the program that opens it
// picks the kind (open_with), so a name that open_with cannot tell apart is TEXT. The program
// using this links ACE_UTIL_OPEN.
static inline ui_file_kind ui_file_kind_of(const char *name, bool exec)
{
    switch (open_with(name, NULL, 0, exec, false)) {
    case OPEN_TERM: case OPEN_SELF: return UI_FILE_PROGRAM;
    case OPEN_HEXEDIT: return UI_FILE_BINARY;
    case OPEN_IMGVIEW: return UI_FILE_IMAGE;
    case OPEN_MDVIEW: return UI_FILE_DOCUMENT;
    case OPEN_PLAYER: return UI_FILE_AUDIO;
    case OPEN_FROTZ: return UI_FILE_STORY;
    case OPEN_CHIP8: return UI_FILE_ROM;
    default: return UI_FILE_TEXT;
    }
}

#endif
