// ui_fileicons.c: uploads the file icons of the art sheet (ui_art_data.h) as FVB images.
#include "ui_fileicons.h"

#include <stdint.h>
#include <stdio.h>
#include <wm_client.h>

#include "art.h"
#include "ui_art_data.h"

#define SIZE 16
#define IMAGE_BYTES (9 + SIZE / 2 * SIZE)

static int drive_slot = -1, folder_slot = -1, file_slot = -1, exec_slot = -1, home_slot = -1, ram_slot = -1;

// Make img an FVB and upload it, taking the slot on the first call.
static int upload_one(int *slot, const art_image *img)
{
    uint8_t fvb[IMAGE_BYTES];
    int n = art_fvb(img, 0, fvb, sizeof fvb);   // the file icons have no ink pixels
    if (n < 0)
        return -1;
    if (*slot < 0)
        *slot = wm_image_alloc();
    return *slot < 0 ? -1 : wm_upload(*slot, fvb, (size_t)n);
}

int ui_fileicons_upload(void)
{
    if (upload_one(&drive_slot, &ART_DRIVE) < 0 || upload_one(&folder_slot, &ART_FOLDER) < 0
        || upload_one(&file_slot, &ART_FILE) < 0 || upload_one(&exec_slot, &ART_EXEC) < 0
        || upload_one(&home_slot, &ART_HOME) < 0 || upload_one(&ram_slot, &ART_RAM) < 0) {
        perror("files: icons upload");
        return -1;
    }
    return 0;
}

int ui_fileicon_drive(void) { return drive_slot; }
int ui_fileicon_folder(void) { return folder_slot; }
int ui_fileicon_file(void) { return file_slot; }
int ui_fileicon_exec(void) { return exec_slot; }
int ui_fileicon_home(void) { return home_slot; }
int ui_fileicon_ram(void) { return ram_slot; }
