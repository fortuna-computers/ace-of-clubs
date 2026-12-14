// files_icons.c: draws the drive and folder icons in code and uploads them
// as FVB images (4 bits per pixel, color 0 transparent).
#include "files_icons.h"

#include <stdint.h>
#include <stdio.h>
#include <wm_client.h>

#define SIZE 16
#define HEADER 9
#define IMAGE_BYTES (HEADER + SIZE / 2 * SIZE)

static int drive_slot = -1, folder_slot = -1;

static void put(uint8_t *img, int x, int y, int color)
{
    uint8_t *b = &img[HEADER + y * (SIZE / 2) + x / 2];
    *b |= (uint8_t)(x % 2 == 0 ? color << 4 : color);
}

static void rect(uint8_t *img, int x0, int y0, int x1, int y1, int edge, int fill)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            put(img, x, y, x == x0 || x == x1 || y == y0 || y == y1 ? edge : fill);
}

static void draw_folder(uint8_t *img)
{
    rect(img, 1, 3, 6, 5, 8, 14);     // the tab
    rect(img, 1, 5, 14, 13, 8, 14);   // the body
}

static void draw_drive(uint8_t *img)
{
    rect(img, 1, 5, 14, 12, 8, 7);    // the box
    for (int x = 3; x <= 12; x++)
        put(img, x, 8, 8);            // the slot
    put(img, 12, 10, 10);             // the light
}

int files_icons_upload(void)
{
    uint8_t drive[IMAGE_BYTES] = { 'F', 'B', 1, SIZE, 0, SIZE, 0, 255, 0 };
    uint8_t folder[IMAGE_BYTES] = { 'F', 'B', 1, SIZE, 0, SIZE, 0, 255, 0 };
    draw_drive(drive);
    draw_folder(folder);
    if (drive_slot < 0)
        drive_slot = wm_image_alloc();
    if (folder_slot < 0)
        folder_slot = wm_image_alloc();
    if (drive_slot < 0 || folder_slot < 0 || wm_upload(drive_slot, drive, sizeof drive) < 0
        || wm_upload(folder_slot, folder, sizeof folder) < 0) {
        perror("files: icons upload");
        return -1;
    }
    return 0;
}

int files_icon_drive(void) { return drive_slot; }
int files_icon_folder(void) { return folder_slot; }
