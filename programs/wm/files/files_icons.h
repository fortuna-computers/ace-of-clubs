// files_icons.h: the file manager's icons (a drive, a folder, a file and a program),
// 16x16 images kept in card slots owned by the program.
#ifndef FILES_ICONS_H
#define FILES_ICONS_H

// Allocate the slots (first call) and upload both images. Call again on
// UI_LOST (the card forgot them). 0, or -1 and errno.
int files_icons_upload(void);
// The slots; -1 until files_icons_upload worked.
int files_icon_drive(void);
int files_icon_folder(void);
int files_icon_file(void);   // a plain file
int files_icon_exec(void);   // a program
int files_icon_home(void);   // a house
int files_icon_ram(void);    // a memory chip (the RAM drive, /tmp)

#endif
