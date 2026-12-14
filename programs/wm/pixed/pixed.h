// pixed.h: the pixel editor's shared state. The widgets (px_canvas, px_palette)
// read and change it; pixed.c owns it and reacts to their hooks.
#ifndef PIXED_H
#define PIXED_H

#include <stdbool.h>

#include "px_image.h"
#include "px_undo.h"

typedef enum { PX_PENCIL, PX_LINE, PX_RECT, PX_FILLED, PX_FILL, PX_PICK, PX_TOOLS } px_tool;

typedef struct {
    px_image im;
    px_undo *undo;
    char path[256];        // "": untitled
    bool modified;
    px_tool tool;
    int primary, secondary;  // 0-15
    int zoom;                // 1, 2, 4, 8, 16, 32
    bool grid;
} px_doc;

#endif
