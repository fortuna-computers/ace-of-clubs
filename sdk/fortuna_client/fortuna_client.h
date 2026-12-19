// Fortuna host client library: builds SPI command bytes and parses the bytes
// the card sends back (doc/protocol.md). It knows nothing about transport:
// sending and receiving over SPI (mode 3) is up to the caller.
//
// Command builders fill buf (at most max bytes) and return the number of
// bytes written, or -1 if buf is too small (or a pointer is null). There is
// one builder for every command in protocol.md.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define FC_PROTOCOL_VERSION 8
#define FC_EVENT_MAX_SIZE 243   // a screenshot chunk: 3 + FC_SCREENSHOT_CHUNK_MAX
#define FC_SCREENSHOT_CHUNK_MAX 240

// ---- Commands ------------------------------------------------------------

// Info query (0x00). The card answers with an FC_EV_INFO event.
int fc_info(uint8_t *buf, size_t max);

// Mode switch (0x01): upper and lower nibble of the parameter byte.
// FC_MODE_GUI: single buffer plus windows (the info query's max_windows is
// not 0); entering it creates the root, window 0, and sends one Expose for
// it. Any mode switch destroys every window.
typedef enum {
    FC_MODE_TERMINAL = 0,
    FC_MODE_SINGLE = 1,
    FC_MODE_DOUBLE = 2,
    FC_MODE_GUI = 3,
} FcMode;
typedef enum {
    FC_RESOLUTION_640X480 = 0,
    FC_RESOLUTION_640X240 = 1,
    FC_RESOLUTION_320X240 = 2,
    FC_RESOLUTION_848X480 = 3,   // 3-5: 16:9, only on a 16:9 monitor (fc_aspect_ratio)
    FC_RESOLUTION_848X240 = 4,
    FC_RESOLUTION_424X240 = 5,
} FcResolution;

// Clears the screen. The card rejects a mode it doesn't support or has no
// memory for, keeping its mode: check with the info query. The resolution is
// ignored for the terminal mode. On a 16:9 monitor the 4:3 resolutions show
// pillarboxed (black bars left and right).
int fc_mode_switch(uint8_t *buf, size_t max, FcMode mode, FcResolution resolution);

// Monitor aspect ratio (0x02): tells the card the monitor's shape, until it
// reboots (the setup menu's saved value is the power-on default). 16:9 adds
// the 16:9 resolutions. The card rejects 4:3 while it shows a 16:9
// resolution: switch to a 4:3 one first.
typedef enum { FC_ASPECT_4_3 = 0, FC_ASPECT_16_9 = 1 } FcAspect;
int fc_aspect_ratio(uint8_t *buf, size_t max, FcAspect aspect);

// Screenshot start (0x03): captures the screen as the monitor shows it
// (graphics and GUI modes; the front buffer with double buffering), without
// the mouse pointer or the FPS overlay, as an FVB file (fvb-convert --to-png
// turns it into a PNG). x, y, w, h: the rectangle, clipped to the screen;
// all 0 = the whole screen. Nothing is sent back yet: ask for the file with
// fc_screenshot_next. A start while a capture runs restarts it; a mode
// switch drops it. Dropped (logged) in terminal mode.
int fc_screenshot_start(uint8_t *buf, size_t max, uint16_t x, uint16_t y, uint16_t w, uint16_t h);

// Screenshot next (0x04): the card answers with one FC_EV_SCREENSHOT event,
// the next up to FC_SCREENSHOT_CHUNK_MAX bytes of the FVB file; keep asking
// until one comes with `last` set. The card reads the screen row by row as
// the chunks go out, so rows sent later may show a newer picture. With no
// capture running (none started, already finished, off-screen rectangle,
// terminal mode, dropped by a mode switch) the answer is an empty last
// chunk. Works in terminal mode too.
int fc_screenshot_next(uint8_t *buf, size_t max);

// Image upload (0x10): stores an FVB file (from fvb-convert) in an image
// slot, 0-1023: 7 + size bytes. The card rejects an upload into a slot in
// use (delete it first), a bad file, or one that doesn't fit (check the
// info query's largest free block): the slot stays as it was, no event.
// A mode switch empties every slot.
int fc_upload_image(uint8_t *buf, size_t max, uint16_t slot, const uint8_t *fvb, uint32_t size);

// Delete image slot (0x12): frees its memory; an empty slot stays empty.
int fc_delete_image(uint8_t *buf, size_t max, uint16_t slot);

// Font upload (0x11): stores an FVF file (from fvf-convert) in a font slot,
// 8-15 (0-7 hold the built-in fonts): 7 + size bytes. Rejected like an
// image upload (slot in use, built-in slot, bad file, no memory): the slot
// stays as it was, no event. A mode switch empties slots 8-15.
int fc_upload_font(uint8_t *buf, size_t max, uint16_t slot, const uint8_t *fvf, uint32_t size);

// Delete font slot (0x13): frees an uploaded font; built-in fonts stay.
int fc_delete_font(uint8_t *buf, size_t max, uint16_t slot);

// Built-in font slots.
enum {
    FC_FONT_FORTUNA = 0,   // 7x14, the default
    FC_FONT_TOSHIBA = 1,   // 8x15
    FC_FONT_VGA = 2,       // 8x16
    FC_FONT_IBM = 3,       // 8x16
    FC_FONT_TINY5 = 4,     // 6x9
};

// Drawing (0x20-0x27, 0x2F-0x31). Coordinates are signed 16-bit: the card clips
// anything off-screen. Colors are palette indices (low 4 bits used today).

typedef struct {
    int16_t x;
    int16_t y;
} FcPoint;

typedef struct {
    int16_t x;
    int16_t y;
    uint8_t color;
} FcPixel;

int fc_clear(uint8_t *buf, size_t max, uint8_t color);
int fc_pixel(uint8_t *buf, size_t max, int16_t x, int16_t y, uint8_t color);
// count pixels, all the same color: 4 + 4 * count bytes.
int fc_pixels(uint8_t *buf, size_t max, const FcPoint *points, uint16_t count, uint8_t color);
// count pixels, each with its own color: 3 + 5 * count bytes.
int fc_pixels_colored(uint8_t *buf, size_t max, const FcPixel *pixels, uint16_t count);
// Both endpoints are drawn.
int fc_line(uint8_t *buf, size_t max, int16_t x0, int16_t y0, int16_t x1, int16_t y1,
            uint8_t color);
// Open polyline, or a filled polygon (closed automatically; the card draws
// nothing for more than 256 points): 5 + 4 * count bytes.
int fc_polyline(uint8_t *buf, size_t max, const FcPoint *points, uint16_t count,
                uint8_t color, bool filled);
// Radius 0 draws one pixel.
int fc_circle(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t radius,
              uint8_t color, bool filled);
// (x, y) is the top-left corner; width or height 0 draws nothing.
int fc_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width, uint16_t height,
            uint8_t color, bool filled);

// Dotted line (0x2F), horizontal or vertical: the pixels whose varying
// coordinate is even (in the target's coordinates), so neighbouring lines
// line up. The card ignores a slanted line (logged). 10 bytes.
int fc_dotted_line(uint8_t *buf, size_t max, int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                   uint8_t color);
// Dotted rectangle outline (0x30), a focus ring: top and bottom rows at x,
// x + 2, ...; left and right columns at y + 2, y + 4, ... between them.
// 10 bytes.
int fc_dotted_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                   uint16_t height, uint8_t color);
// Bevel rectangle (0x31): top row and left column in top_left, bottom row and
// right column in bottom_right (the top-right and bottom-left corners too).
// 11 bytes.
int fc_bevel_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                  uint16_t height, uint8_t top_left, uint8_t bottom_right);

// Image (0x29): draws the whole image of a slot with its top-left corner at
// (x, y), skipping its transparent color. An empty slot draws nothing.
int fc_image(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t slot);

// Advanced image (0x2A): the sub-region (when `region` is set; clipped to
// the image) is cut first, then flipped, then rotated clockwise; (x, y) is
// the top-left corner of the result. 8 bytes, or 16 with a region.
typedef enum { FC_ROTATE_0 = 0, FC_ROTATE_90 = 1, FC_ROTATE_180 = 2, FC_ROTATE_270 = 3 } FcRotation;
typedef struct {
    bool flip_h;
    bool flip_v;
    FcRotation rotation;   // clockwise
    bool region;
    uint16_t rx, ry, rw, rh;
} FcImageOptions;
int fc_image_advanced(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t slot,
                      const FcImageOptions *opt);

// Raw pixels (0x2B): a width x height rectangle at (x, y), drawn straight
// into the framebuffer (no slot, no transparency). `pixels` is packed like
// FVB format 0: two per byte, first in the high nibble, each row padded to
// a whole byte: 9 + (width + 1) / 2 * height bytes.
int fc_raw_pixels(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                  uint16_t height, const uint8_t *pixels);

// Text (0x28): len bytes of UTF-8 drawn as one line (no line breaks, no
// wrapping) with the top-left corner of the first character at (x, y).
// Ink in fg, the rest of each character cell in bg, or left alone with
// FC_TRANSPARENT. Characters the font lacks, and malformed UTF-8, draw the
// font's replacement character. An empty slot draws nothing.
// 11 + len bytes.
enum { FC_TRANSPARENT = 255 };
int fc_text(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t font_slot, uint8_t fg,
            uint8_t bg, const char *utf8, uint16_t len);

// Swap buffers (0x2C): shows what was drawn, at the card's next VSync;
// commands sent after it run after the swap. In single-buffer mode it only
// waits for the VSync, so drawing right after it does not tear. In GUI
// mode too it only waits (windows swap with fc_swap_window). With frame
// events on (fc_frame_events, window 0), an FC_EV_FRAME_SHOWN event
// follows each one in graphics mode.
int fc_swap(uint8_t *buf, size_t max);

// Show FPS (0x2D): an overlay in the top-right corner with the swaps (0x2C)
// done in the last second. The card draws it on top of the screen without
// touching the pixels. Off when the card starts.
int fc_show_fps(uint8_t *buf, size_t max, bool on);

// Scroll (0x2E): moves the whole screen's contents by (dx, dy); positive dx
// moves them left, positive dy up. The exposed area gets color. Vertical
// scrolling is the fastest; horizontal is slower, an odd dx slower still.
// In GUI mode it scrolls the target part within the clip rectangle
// (fc_set_clip): a double-buffered client area's back buffer, or what
// shows on screen; there, pixels whose source was covered or off the
// screen also get color and come back as Exposes.
int fc_scroll(uint8_t *buf, size_t max, int16_t dx, int16_t dy, uint8_t color);

// Demo (0xF0): the card shows its built-in demo and API reference, driven by
// its own keyboard and mouse, until it is reset. It ignores every byte sent
// after this one and sends no keyboard or mouse events.
int fc_demo(uint8_t *buf, size_t max);

// Mouse-motion events (0x96): on or off for one window (off when it is
// created, unless FC_WINDOW_MOTION). In GUI mode they go to the window and
// part under the pointer (or the window pressed, while a button is held);
// window 0 is the root. In graphics mode the screen is window 0, the only one. Button
// events are always sent in graphics mode (in terminal mode, and during the
// demo, the mouse is the card's own).
int fc_motion_events(uint8_t *buf, size_t max, uint16_t window, bool on);

// Part of a window an event is about (FcEvent.part, fc_set_target).
typedef enum {
    FC_PART_CLIENT = 0,    // the application's area (outside GUI mode: the screen)
    FC_PART_FRAME = 1,     // the ring around it the window manager draws
} FcPart;

// Window flags (FcWindow.flags).
enum {
    FC_WINDOW_POPUP = 1 << 0,    // above every normal window, never has a frame
    FC_WINDOW_MOTION = 1 << 1,   // mouse-motion events on from the start
};

enum {
    FC_PLACE_AUTO = -32768,      // x and y both: the card places the window
    FC_BACKGROUND_NONE = 255,    // the card doesn't fill exposed areas
};

// Frame widths around a window's client area, in pixels.
typedef struct {
    uint16_t top, left, bottom, right;
} FcInsets;

// A window to create. Fields left out of a designated initializer are 0:
// background black, no flags, no frame.
typedef struct {
    uint16_t id;          // chosen by the host; 0 is the root
    int16_t x, y;         // outer corner on screen (FC_PLACE_AUTO: the card's choice)
    uint16_t w, h;        // outer size, frame included (both 0: a default size)
    uint8_t background;   // color the card fills exposed areas with, or FC_BACKGROUND_NONE
    uint8_t flags;        // FC_WINDOW_*
    FcInsets insets;      // frame widths (0 for a popup)
} FcWindow;

// Create window (0x90), GUI mode: the window appears on top of its layer
// (popups above normal windows) and gets Exposes for what shows of it. The
// focus doesn't move. Dropped (logged by the card) when the id is 0 or in
// use, the table is full (FcInfo.max_windows), only one of w and h is 0, or
// a popup has insets. When the card chose the position (FC_PLACE_AUTO,
// cascading from the top-left) or the size (half the screen each way), a
// FC_EV_CONFIGURED event with the geometry comes before the Exposes.
int fc_create_window(uint8_t *buf, size_t max, const FcWindow *window);

// Destroy window (0x91), GUI mode: the window disappears, its events still
// queued are dropped, and the windows it uncovers get Exposes. Don't reuse
// its id right away: events for it may still be on their way.
int fc_destroy_window(uint8_t *buf, size_t max, uint16_t id);

// Configure window (0x92), GUI mode: moves or resizes the window to this
// outer rectangle (frame included), keeping its place in the stack. A move
// copies what showed of it, so only the parts that come out from under
// other windows or the screen's edge get Exposes; a resize exposes the
// whole window. The windows it uncovers get Exposes too. No FC_EV_CONFIGURED
// comes back: the geometry is the one given (FC_PLACE_AUTO is an ordinary
// position here). Dropped (logged by the card) for the root, an unknown
// window, or w or h = 0.
int fc_configure_window(uint8_t *buf, size_t max, uint16_t id, int16_t x, int16_t y,
                        uint16_t w, uint16_t h);

// Set focus (0x93), GUI mode: keyboard events go to this window from now
// on, and it is raised to the top of its layer (what was covered of it gets
// Exposes). When the focus moves, a FC_EV_FOCUS_CHANGED event comes back,
// before those Exposes. A mouse press also raises and focuses the window
// under the pointer (a popup is only raised). Dropped (logged by the card)
// for an unknown window.
int fc_set_focus(uint8_t *buf, size_t max, uint16_t id);

// Set target (0x94), GUI mode: drawing commands (0x20-0x2B) then draw into
// this part of the window, in that part's coordinates, clipped to it.
// Entering GUI mode targets the root's client area (the whole screen; the
// root's frame is empty). A window that doesn't exist leaves no target:
// drawing is dropped until the next set target. Client coordinates start at
// the client area's corner, frame coordinates at the window's outer corner;
// frame drawing never touches the client area. Clears the clip rectangle
// (fc_set_clip).
int fc_set_target(uint8_t *buf, size_t max, uint16_t window, FcPart part);

// Set insets (0x95), GUI mode: the window's frame widths change, and the
// whole window, frame and client area, is filled with its background and
// exposed again. Insets larger than the window leave no client area.
// Dropped (logged by the card) for the root, a popup or an unknown window.
int fc_set_insets(uint8_t *buf, size_t max, uint16_t window, FcInsets insets);

// A frame zone (GUI mode): a rectangle on a window's frame, in frame
// coordinates (the window's outer corner), and what a left press there does.
// Each coordinate is anchored on its own, so zones follow the window's size:
// x1, y1 >= 0 count from the left/top, < 0 from the right/bottom; x2, y2
// (exclusive) > 0 count from the left/top, <= 0 from the right/bottom
// (0 = the edge). With a 20 px title bar and a 4 px border: title bar
// (4, 4)-(-44, 24), close button (-24, 4)-(-4, 24), bottom-right corner
// (-8, -8)-(0, 0).
typedef struct {
    int16_t x1, y1, x2, y2;
    uint8_t action;       // FC_ZONE_*
} FcZone;

enum {
    FC_ZONE_MOVE = 1,     // the card drags the window (task 17.9)
    FC_ZONE_RESIZE_TOP = 2,   // the card resizes it (task 17.10): an edge...
    FC_ZONE_RESIZE_BOTTOM = 3,
    FC_ZONE_RESIZE_LEFT = 4,
    FC_ZONE_RESIZE_RIGHT = 5,
    FC_ZONE_RESIZE_TOP_LEFT = 6,   // ...or a corner
    FC_ZONE_RESIZE_TOP_RIGHT = 7,
    FC_ZONE_RESIZE_BOTTOM_LEFT = 8,
    FC_ZONE_RESIZE_BOTTOM_RIGHT = 9,
    FC_ZONE_SETS = 8,          // zone sets 0-7
    FC_ZONE_MAX = 16,          // zones per set
    FC_ZONE_SET_NONE = 255,    // fc_window_zone_set: no zones
};

// Button N (0-127): a FC_EV_FRAME_BUTTON event at the press and at the release.
#define FC_ZONE_BUTTON(n) ((uint8_t)(0x80 + (n)))

// Define zone set (0x97), GUI mode: set (0-7) gets these zones (up to 16,
// 0 = none), replacing the ones it had; every window using it follows at
// once. A left press in a window's frame is checked against its set's zones
// in order, the first match winning; zones that resolve to nothing on a
// small window are skipped. Presses in the client area, presses that hit no
// zone, and right or middle presses go out as mouse-button events. A move
// zone: the card drags the window ("configured" at the release if it
// moved; Esc puts it back). A resize zone: the card draws a rubber band
// (an inverted outline over the screen, the window itself unchanged) that
// follows the pointer, and sends FC_EV_RESIZE_REQUESTED at the release
// unless the band is the window's own rectangle; the host answers with
// configure (or doesn't); Esc cancels. Entering GUI mode
// empties every set. Dropped (logged by the card) for a set past 7, more
// than 16 zones, or a reserved action.
int fc_define_zone_set(uint8_t *buf, size_t max, uint8_t set, const FcZone *zones,
                       uint8_t count);

// Window zone set (0x98), GUI mode: the zone set (0-7, or FC_ZONE_SET_NONE)
// the window's frame uses. New normal windows use set 0. Dropped (logged by
// the card) for the root, a popup, an unknown window or set.
int fc_window_zone_set(uint8_t *buf, size_t max, uint16_t id, uint8_t set);

// Set background (0x99), GUI mode: the color (FC_BACKGROUND_NONE: none)
// the card fills the window's newly visible areas with from now on, as
// create's background; the root's too (black on entering GUI mode: a
// desktop color there hides the moment before the WM repaints). Nothing is
// filled or exposed at once. Dropped (logged by the card) for an unknown id.
int fc_set_background(uint8_t *buf, size_t max, uint16_t id, uint8_t color);

// Set clip (0x9A): drawing commands (0x20-0x2B) then draw only inside this
// rectangle, in the target part's coordinates, as well as inside what the
// part shows; everything is cut at the pixel (half a glyph, an image's
// edge), and clear (0x20) fills only that. A width or height of 0 draws
// nothing. It follows the window when it moves, and lasts until the next
// fc_set_target (the way to clear it: set the same target again), the
// target's destruction or a mode switch, so one client's clip never reaches
// another's drawing. Exposes and hit-testing ignore it. In graphics mode it
// clips the screen (window 0's client area) until the next mode switch;
// scroll (0x2E) ignores it. Dropped (logged by the card) in GUI mode
// without a target.
int fc_set_clip(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t w, uint16_t h);

// Double buffer (0x9B, GUI mode): gives a window's client area a back
// buffer. Drawing into the client (fc_set_target) then goes to the back
// buffer, and fc_swap_window shows it. Costs 2 x ((w + 1) / 2) x h bytes
// of the image and font memory (FcInfo.available_memory) for a w x h
// client area, as two blocks of half that (each must fit
// FcInfo.largest_free_block); when they don't fit, the card logs it and
// the window stays single-buffered (check the info query first). Turning
// it on keeps the picture; one Expose of the whole client area asks for a
// first frame. From then on the card repaints the client area itself from
// what was last swapped in (moves, raises, windows closing above it): no
// Exposes for it, except one whole-client Expose when a configure or new
// insets change its size (both buffers are made again, filled with the
// window's background; if they no longer fit, the window becomes
// single-buffered, logged). The frame is never buffered. Off frees the
// buffers; the screen keeps what it shows.
int fc_double_buffer(uint8_t *buf, size_t max, uint16_t id, bool on);

// Swap window (0x9C, GUI mode): at the next VSync the window's back buffer
// becomes its front buffer and the card copies it to the screen, ahead of
// the video (no tearing); commands after it wait for that VSync, as after
// fc_swap. The new back buffer holds the frame before last. A window
// without a back buffer only waits for the VSync. Each swap waits for a
// VSync of its own: two windows swapped one after the other show on two
// consecutive VSyncs. Dropped (logged) for an unknown window.
int fc_swap_window(uint8_t *buf, size_t max, uint16_t id);

// Frame events (0x9D): on or off for one window (off when it is created).
// When on, each swap of the window (fc_swap_window; in graphics mode fc_swap,
// window 0) sends an FC_EV_FRAME_SHOWN event once the frame is on screen,
// with the card's VSync count: a host can pace itself at 60 fps without an
// echo round trip, and see when it missed a VSync. Graphics mode's switch
// (window 0) lasts across mode switches.
int fc_frame_events(uint8_t *buf, size_t max, uint16_t window, bool on);

// Mouse pointer (0xF2): show or hide it. It shows by default whenever a mouse
// is connected; a hidden pointer stays hidden across mouse hot-plug and mode
// switches. The card moves it by itself, from the mouse; the image is fixed.
int fc_pointer(uint8_t *buf, size_t max, bool show);

// Echo (0xF3): the card sends the byte back as an echo event (FC_EV_ECHO),
// after every event queued before it: a host can check that the command
// stream is in sync, or mark a point in the event stream.
int fc_echo(uint8_t *buf, size_t max, uint8_t byte);

// Defragment (0xF4): compacts the memory of uploaded images and fonts so its
// free bytes become one block; slots keep their numbers and contents. Worth
// sending when the info query's largest free block is well below the
// available memory and an upload needs more than the largest block.
int fc_defragment(uint8_t *buf, size_t max);

// ---- Events --------------------------------------------------------------

// For window managers (GUI mode). Every keyboard and mouse event goes to the
// WM first, tagged with its window and part; the WM handles it, passes it on
// to the application, or drops it (the card has no key grabs: Alt+Tab and
// other shortcuts are the WM's).
// - A key's release is tagged with the window its press went to, even if
//   the focus moved since. A WM that keeps a press for itself (a shortcut)
//   must keep its release too, or the application sees a release without
//   a press.
// - Applications read FcEvent.modifiers, which every event carries, rather
//   than tracking modifier keys themselves: those presses may have gone to
//   another window or been kept by the WM.
// - Decorations are drawn after fc_set_target(id, FC_PART_FRAME), on Expose
//   events for the frame; frame drawing never touches the client area.
// - Zones (fc_define_zone_set) let the card move and resize windows and
//   press frame buttons; act on a frame button's release with `inside` set.
// - Double clicks: the card marks the second press (double_click in
//   FcMouseButton) of the same button within 400 ms and 4 px of the first,
//   on the same window and part; every press and release still comes as
//   usual, so a widget acts on the first click and adds the double-click
//   action on the second. A third quick press counts as a first again.
//   On a move zone (title bar) the first press drags as usual, and the
//   second, if the first didn't move the window, comes as a left-button
//   press on the frame part, marked, in frame coordinates, and doesn't
//   drag (its release comes too): maximize or restore there. Frame
//   buttons and resize zones are never marked.
// - Widgets: fc_set_clip keeps each one inside its own rectangle; set it
//   after fc_set_target, which clears it.
// The demo's API reference (fc_demo) has a page on this and a first-window
// example.

typedef enum {
    FC_EV_KEYBOARD = 0,
    FC_EV_MOUSE_BUTTON = 1,
    FC_EV_MOUSE_MOTION = 2,
    FC_EV_INFO = 3,
    FC_EV_ECHO = 4,
    FC_EV_EXPOSE = 5,      // GUI mode only
    FC_EV_CONFIGURED = 6,  // GUI mode only
    FC_EV_RESIZE_REQUESTED = 7,   // GUI mode only
    FC_EV_FRAME_BUTTON = 8,    // GUI mode only
    FC_EV_FOCUS_CHANGED = 9,   // GUI mode only
    FC_EV_SCREENSHOT = 10,     // one per fc_screenshot_next
    FC_EV_FRAME_SHOWN = 11,    // after a swap, with fc_frame_events on
    FC_EV_ASPECT_CHANGED = 12, // the user changed the aspect ratio in the card's setup
                               // menu (graphics and GUI mode): query the info, since a
                               // 16:9 resolution was switched to its 4:3 one (cleared)
    // Not from the card: a first byte of a type this library can't parse
    // (yet). One byte was consumed; the stream is probably out of sync.
    FC_EV_ERROR = 0xFF,
} FcEventType;

// Resolution bits (FcInfo.resolutions_single / resolutions_double).
enum {
    FC_RES_640X480 = 1 << 0,
    FC_RES_640X240 = 1 << 1,
    FC_RES_320X240 = 1 << 2,
    FC_RES_848X480 = 1 << 3,   // 16:9 ones: only while the monitor is 16:9
    FC_RES_848X240 = 1 << 4,
    FC_RES_424X240 = 1 << 5,
};

// Mouse buttons (FcMouseButton.button; bit n of FcMouseMotion.buttons is
// button n). The wheel comes as presses of buttons 3 and 4, one per notch.
enum {
    FC_BUTTON_LEFT = 0,
    FC_BUTTON_RIGHT = 1,
    FC_BUTTON_MIDDLE = 2,
    FC_BUTTON_WHEEL_UP = 3,
    FC_BUTTON_WHEEL_DOWN = 4,
};

typedef struct {
    uint8_t hid;           // USB HID key code (modifier keys: 0xE0-0xE7)
    uint32_t ch;           // Unicode character from the card's layout, 0 = none
                           // (arrows, F1...); Ctrl/Alt/Super don't change it
} FcKey;

typedef struct {
    uint8_t button;        // FC_BUTTON_*
    bool double_click;     // a press: the second of a double click (left, right
                           // or middle; see protocol.md § Events)
    int16_t x, y;          // pointer position in the part's coordinates
                           // (outside GUI mode: framebuffer pixels)
} FcMouseButton;

typedef struct {
    int16_t x, y;          // pointer position after the move, as in FcMouseButton
    int16_t dx, dy;        // mouse movement (also at the screen edge, where the pointer stops)
    uint8_t buttons;       // held now, bit n = button n
} FcMouseMotion;

// An area of a window to repaint (GUI mode): the card has filled it with
// the window's background. Exposes for one window come in a row, count
// telling how many are still to come (0 = last), so a host may wait for
// count 0 and repaint once.
typedef struct {
    int16_t x, y;          // in the part's coordinates (FcEvent.part)
    uint16_t w, h;
    uint8_t count;
} FcExpose;

// The geometry the card chose for a window (GUI mode): its position and
// size when created with FC_PLACE_AUTO or a size of 0 x 0 (before the
// window's Exposes). Not sent back for the host's own configure.
typedef struct {
    int16_t x, y;          // outer corner on screen
    uint16_t w, h;         // outer size, frame included
} FcConfigured;

// A resize zone's drag ended (GUI mode): the rubber band's rectangle at
// the release, at least the window's insets plus one client pixel each
// way. The window hasn't changed: the host sends configure if it agrees.
typedef struct {
    int16_t x, y;          // outer corner on screen (a left or top edge moves it)
    uint16_t w, h;         // outer size, frame included
} FcResizeRequested;

// A left press on a button zone (GUI mode), and its release (FcEvent.pressed).
// Mouse events don't come for that press and release; motion events and
// other buttons pressed meanwhile come as usual, to the frame. A window
// manager draws the pressed look on the press and acts only on a release
// inside the zone, so sliding off cancels.
typedef struct {
    uint8_t button;        // N of FC_ZONE_BUTTON(N)
    bool inside;           // the release: the pointer still in the zone (true at the press)
} FcFrameButton;

// The focus moved (GUI mode) to FcEvent.window: a mouse press, set focus,
// or the focused window destroyed. Before the Exposes the change causes.
typedef struct {
    uint16_t previous;     // the window that had it
} FcFocusChanged;

// A swap of FcEvent.window (0 in graphics mode) went on screen at this
// VSync (the card's count, low 16 bits). Consecutive frames 1 apart: none
// missed; 2: the frame came a VSync late.
typedef struct {
    uint16_t vsync;
} FcFrameShown;

// A piece of a screenshot's FVB file (fc_screenshot_next), in order: the
// header comes first. last: the file is complete (an empty last chunk: no
// capture was running).
typedef struct {
    bool last;
    uint8_t length;        // 0..FC_SCREENSHOT_CHUNK_MAX
    uint8_t data[FC_SCREENSHOT_CHUNK_MAX];
} FcScreenshotChunk;

enum { FC_OUTPUT_VGA = 0, FC_OUTPUT_DVI = 1, FC_OUTPUT_EMULATOR = 2 };

typedef struct {
    uint8_t protocol_version;
    uint8_t mode;          // FcMode: 0 terminal, 1 graphics single buffer, 2 double
                           // buffer, 3 GUI
    uint8_t resolution;    // FcResolution: 0 640x480, 1 640x240, 2 320x240,
                           // 3 848x480, 4 848x240, 5 424x240
    uint32_t total_memory;
    uint32_t available_memory;
    uint32_t largest_free_block;
    uint8_t resolutions_single;
    uint8_t resolutions_double;
    bool keyboard_connected;
    bool mouse_connected;
    uint8_t output_type;   // FC_OUTPUT_*
    uint16_t max_spi_clock_khz;
    uint8_t max_windows;   // GUI mode's windows, root included; 0 = no GUI mode
    bool window_double_buffer;   // GUI mode's windows can be double-buffered (0x9B)
} FcInfo;

typedef struct {
    FcEventType type;
    bool pressed;
    uint8_t modifiers;     // bit 0 Shift, 1 Ctrl, 2 Alt, 3 Super
    uint16_t window;       // keyboard, mouse, Expose, configured, resize-requested,
                           // frame-button and frame-shown events: their window (0
                           // outside GUI mode: the screen); focus changed: the new
                           // focus; 0 for the others
    FcPart part;           // mouse and Expose events: the part of the window (frame
                           // buttons: frame);
                           // client for the others
    union {
        FcKey key;         // FC_EV_KEYBOARD
        FcMouseButton mouse_button;   // FC_EV_MOUSE_BUTTON
        FcMouseMotion mouse_motion;   // FC_EV_MOUSE_MOTION
        FcInfo info;       // FC_EV_INFO
        uint8_t echo;      // FC_EV_ECHO
        FcExpose expose;   // FC_EV_EXPOSE
        FcConfigured configured;   // FC_EV_CONFIGURED
        FcResizeRequested resize_requested;   // FC_EV_RESIZE_REQUESTED
        FcFrameButton frame_button;   // FC_EV_FRAME_BUTTON
        FcFocusChanged focus_changed;   // FC_EV_FOCUS_CHANGED
        FcScreenshotChunk screenshot;   // FC_EV_SCREENSHOT
        FcFrameShown frame_shown;   // FC_EV_FRAME_SHOWN
        FcAspect aspect;   // FC_EV_ASPECT_CHANGED: the monitor's new shape
        uint8_t error_byte;   // FC_EV_ERROR
    };
} FcEvent;

// Collects the bytes of one event; feed it every byte received from the card.
typedef struct {
    uint8_t buf[FC_EVENT_MAX_SIZE];
    size_t len;
} FcParser;

void fc_parser_init(FcParser *p);

// Feeds one received byte. Returns true, filling *out, when it completes an
// event. Idle bytes (0xFF between events) are skipped.
bool fc_parser_feed(FcParser *p, uint8_t byte, FcEvent *out);
