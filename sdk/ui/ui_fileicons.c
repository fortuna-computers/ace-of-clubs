// ui_fileicons.c: draws the drive and folder icons in code and uploads them
// as FVB images (4 bits per pixel, color 0 transparent).
#include "ui_fileicons.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <wm_client.h>

#define SIZE 16
#define HEADER 9
#define IMAGE_BYTES (HEADER + SIZE / 2 * SIZE)

static int drive_slot = -1, folder_slot = -1, file_slot = -1, exec_slot = -1, home_slot = -1, ram_slot = -1;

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

static void draw_file(uint8_t *img)
{
    for (int y = 1; y <= 14; y++) {
        for (int x = 3; x <= 12; x++) {
            if (x - 9 > y)
                continue;   // the folded corner is cut off
            bool edge = x == 3 || x == 12 || y == 1 || y == 14 || x - 9 == y;
            put(img, x, y, edge ? 8 : 15);
        }
    }
}

static void draw_exec(uint8_t *img)
{
    rect(img, 1, 2, 14, 13, 8, 15);   // the window
    for (int y = 3; y <= 4; y++)      // its title bar
        for (int x = 2; x <= 13; x++)
            put(img, x, y, 1);
}

static void draw_home(uint8_t *img)
{
    for (int i = 0; i < 6; i++) {         // the roof: a triangle, edge then fill
        for (int x = 7 - i; x <= 8 + i; x++)
            put(img, x, 1 + i, x == 7 - i || x == 8 + i || i == 0 ? 8 : 1);
    }
    rect(img, 2, 7, 13, 7, 8, 8);         // the eaves
    rect(img, 3, 8, 12, 14, 8, 14);       // the walls
    rect(img, 7, 10, 9, 14, 8, 6);        // the door
}

static void draw_ram(uint8_t *img)
{
    rect(img, 3, 3, 12, 12, 8, 7);        // the chip
    for (int y = 4; y <= 11; y += 2) {    // pins on both long sides
        put(img, 1, y, 8);
        put(img, 2, y, 8);
        put(img, 13, y, 8);
        put(img, 14, y, 8);
    }
    put(img, 5, 5, 10);                   // the notch
}

// Draw one icon into a transparent image and upload it, taking the slot on the first call.
static int upload_one(int *slot, void (*draw)(uint8_t *))
{
    uint8_t img[IMAGE_BYTES] = { 'F', 'B', 1, SIZE, 0, SIZE, 0, 0, 0 };   // color 0 is transparent
    draw(img);
    if (*slot < 0)
        *slot = wm_image_alloc();
    return *slot < 0 ? -1 : wm_upload(*slot, img, sizeof img);
}

int ui_fileicons_upload(void)
{
    if (upload_one(&drive_slot, draw_drive) < 0 || upload_one(&folder_slot, draw_folder) < 0
        || upload_one(&file_slot, draw_file) < 0 || upload_one(&exec_slot, draw_exec) < 0
        || upload_one(&home_slot, draw_home) < 0
        || upload_one(&ram_slot, draw_ram) < 0) {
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
