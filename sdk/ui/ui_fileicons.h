// ui_fileicons.h: the file manager's icons (a drive, a folder, a file and a program),
// 16x16 images kept in card slots owned by the program.
#ifndef UI_FILEICONS_H
#define UI_FILEICONS_H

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

#endif
