// px_canvas: the zoomed pixel grid. A custom widget: it paints the visible
// part of the image as rectangles, and turns mouse strokes into tool calls
// on doc->im plus one undo step per stroke.
#ifndef PX_CANVAS_H
#define PX_CANVAS_H

#include "pixed.h"
#include "ui.h"

typedef struct {
    void (*edited)(void *user);                       // a stroke ended: the undo step is recorded
    void (*pointer)(void *user, int x, int y);        // image cell under the pointer; x < 0: outside
    void (*picked)(void *user, int button, int color);   // Pick: the cell's color (UI_BUTTON_*)
    void (*scrolled)(void *user, int dx, int dy);     // the wheel asks to move the view by cells
} px_canvas_hooks;

ui_widget *px_canvas_new(ui_widget *parent, int x, int y, int w, int h, px_doc *doc,
                         const px_canvas_hooks *hooks, void *user);
// The first visible cell. The program keeps it inside the image.
void px_canvas_set_origin(ui_widget *c, int ox, int oy);
// Whole cells that fit the widget now (at the doc's zoom), at least 1.
void px_canvas_view_cells(ui_widget *c, int *cols, int *rows);
// True while a stroke is in progress: the program must not change the image.
bool px_canvas_busy(ui_widget *c);
// Repaint all, after the image, zoom, grid or transparent index changed.
void px_canvas_refresh(ui_widget *c);
// Repaint the image cells r (after undo or redo).
void px_canvas_refresh_rect(ui_widget *c, px_rect r);

#endif
