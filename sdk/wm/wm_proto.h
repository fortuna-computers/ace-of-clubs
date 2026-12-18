// The window manager's protocol (tasks 9.0.3, 9.1.1, 9.1.3, 9.2.1, 9.2.9, 9.2.12, 9.2.13, 12.3b, 9.17d): the messages GUI programs
// (clients) and the window manager (programs/wm/wm) exchange over POSIX
// message queues. Shared by the client library (wm_client.h) and the WM.
// doc/wm.md has the tables; this file is their code.
//
// A message is a type byte, then fixed little-endian fields; text and data
// come last and run to the message's end. wm_pack and wm_unpack convert
// between bytes and wm_msg; data pointers in an unpacked message point into
// the bytes it was unpacked from.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fortuna_client.h"

#define WM_PROTO_VERSION 11

#define WM_QUEUE "/wm"                 // the WM's well-known queue (HELLO)
#define WM_QUEUE_OUT "/wm.%d.out"      // client -> WM: requests and drawing
#define WM_QUEUE_IN "/wm.%d.in"        // WM -> client: replies and events

#define WM_HELLO_MAXMSG 16             // /wm
#define WM_HELLO_MSGSIZE 16
#define WM_OUT_MAXMSG 16               // .out: 16 x 8 KB (PSRAM)
#define WM_OUT_MSGSIZE 8192
#define WM_IN_MAXMSG 64                // .in: 64 x 64 B
#define WM_IN_MSGSIZE 64

#define WM_BATCH_MAX (256 * 1024)      // a DRAW batch or an UPLOAD file, at most
#define WM_TITLE_MAX 63                // bytes of a window title (UTF-8)
#define WM_LIST_TITLE_MAX 40           // bytes of a title in LIST_WINDOW
#define WM_PLACE_AUTO (-32768)         // WINDOW_CREATE x and y: the WM places it

// DRAW and UPLOAD flags.
#define WM_CHUNK_MORE 0x01             // more messages of this batch follow
#define WM_CHUNK_CONT 0x02             // a continuation (no total length field)

// WINDOW_CREATE flags.
#define WM_WINDOW_MOTION 0x01          // mouse-motion events
#define WM_WINDOW_POPUP 0x02           // a popup: no frame, above normal windows
#define WM_WINDOW_FIXED 0x04           // no resizing, no maximize (dialogs)
#define WM_WINDOW_MODAL 0x08           // a modal dialog: blocks its owner (task 9.2.12)
#define WM_WINDOW_DOUBLE 0x10          // the card's back buffer (0x9B); ENOMEM error if it doesn't fit (task 9.17f1)
#define WM_WINDOW_FRAMES 0x20          // "frame shown" events (0x9D), as WM_EV_FRAME

// LIST_WINDOW flags.
#define WM_LIST_POPUP 0x01
#define WM_LIST_FOCUSED 0x02
#define WM_LIST_MOTION 0x04
#define WM_LIST_MENUS 0x08             // the window has menus (MENU_SET)
#define WM_LIST_MINIMIZED 0x10
#define WM_LIST_MAXIMIZED 0x20
#define WM_LIST_FIXED 0x40
#define WM_LIST_MODAL 0x80

// Window states (WINDOW_STATE, STATE; task 9.1.3).
#define WM_STATE_NORMAL 0
#define WM_STATE_MINIMIZED 1
#define WM_STATE_MAXIMIZED 2

// Menus (MENU_SET, task 9.1.1): a flat list of items, each with a depth:
// 0 a title in the menu bar, 1 an item in its drop-down, 2 an item in a
// submenu. An item followed by items one level deeper is a submenu's parent.
#define WM_MENU_SEPARATOR 0x01         // item flags: a separator line (label empty, id ignored)
#define WM_MENU_DISABLED 0x02          // greyed, can't be picked; its shortcut is swallowed
#define WM_MENU_CHECKED 0x04           // a check mark before the label

#define WM_MOD_SHIFT 0x01              // shortcut modifiers (the card's FcEvent.modifiers bits)
#define WM_MOD_CTRL 0x02
#define WM_MOD_ALT 0x04
#define WM_MOD_SUPER 0x08

// A shortcut's key: 0 none, a Unicode character (a letter matches either
// case), or WM_KEY_HID(code) for keys without one (F1-F12, arrows, Delete...).
#define WM_KEY_HID_FLAG 0x80000000u
#define WM_KEY_HID(code) (WM_KEY_HID_FLAG | (uint32_t)(code))

#define WM_MENU_DEPTH_MAX 2            // submenus one level deep (provisional)
#define WM_MENU_TITLES_MAX 12
#define WM_MENU_ITEMS_MAX 255
#define WM_MENU_LABEL_MAX 40           // bytes of an item's label
#define WM_MENU_TITLE_LABEL_MAX 20     // bytes of a title's label
#define WM_MENU_ITEM_FIXED 9           // an item's bytes before its label
// A popup menu's items (MENU_POPUP, task 9.2.9) have no titles: depth 0 an
// item, 1 a submenu item. Their shortcuts are shown, not bound.

// The theme's colors by role (THEME_GET, THEME; task 9.2.1): THEME carries a
// table the WM fills and clients index with these. A client that knows more
// roles than the table holds uses its own defaults for the rest, so new
// roles go at the end.
typedef enum {
    WM_COLOR_FACE,                 // window background, button faces
    WM_COLOR_TEXT,                 // text on FACE
    WM_COLOR_TEXT_DISABLED,        // disabled text
    WM_COLOR_EDGE,                 // outlines
    WM_COLOR_BEVEL_LIGHT,          // the light side of a bevel
    WM_COLOR_BEVEL_DARK,           // the dark side of a bevel
    WM_COLOR_FIELD,                // text field and list background
    WM_COLOR_FIELD_TEXT,           // their text
    WM_COLOR_HIGHLIGHT,            // selection
    WM_COLOR_HIGHLIGHT_TEXT,       // selected text
    WM_COLOR_FOCUS,                // the focus rectangle
    WM_COLOR_COUNT,
} wm_color_role;

#define WM_THEME_COLORS_MAX 32         // THEME's table, at most

// Data bytes that fit in one DRAW or UPLOAD message after its header.
#define WM_DRAW_FIRST_DATA (WM_OUT_MSGSIZE - 8)
#define WM_DRAW_CONT_DATA (WM_OUT_MSGSIZE - 4)
#define WM_UPLOAD_FIRST_DATA (WM_OUT_MSGSIZE - 10)
#define WM_UPLOAD_CONT_DATA (WM_OUT_MSGSIZE - 6)

// The clipboard (task 9.2.13): CLIP_SET is chunked as UPLOAD (id = the
// type), CLIP_GET is answered by CLIP_DATA messages, then a REPLY.
#define WM_CLIP_MAX 65536              // bytes the clipboard holds, at most
#define WM_CLIP_TEXT 0                 // the clipboard's type: UTF-8 text (the only one now)
#define WM_CLIP_DATA_MAX (WM_IN_MSGSIZE - 3)   // bytes of one CLIP_DATA

// Screenshots (task 12.3b): SHOT is answered by SHOT_DATA messages (the
// card's FVB file, in order), then a REPLY. A card chunk is up to 240
// bytes and an .in message 64, so each chunk goes out as up to 4 SHOT_DATA.
#define WM_SHOT_SCREEN 0               // SHOT's what: the whole screen
#define WM_SHOT_WINDOW 1               // the focused window, frame included
#define WM_SHOT_DATA_MAX (WM_IN_MSGSIZE - 3)   // bytes of one SHOT_DATA

typedef enum {
    WM_HELLO = 0x01,

    WM_WINDOW_CREATE = 0x10,
    WM_WINDOW_DESTROY = 0x11,
    WM_WINDOW_CONFIGURE = 0x12,
    WM_WINDOW_TITLE = 0x13,
    WM_WINDOW_MOTION_SET = 0x14,
    WM_MENU_SET = 0x15,
    WM_WINDOW_STATE = 0x16,
    WM_MENU_POPUP = 0x17,
    WM_DRAW = 0x18,
    WM_IMAGE_ALLOC = 0x20,
    WM_IMAGE_FREE = 0x21,
    WM_FONT_ALLOC = 0x22,
    WM_FONT_FREE = 0x23,
    WM_UPLOAD = 0x24,
    WM_SYNC = 0x30,
    WM_LIST = 0x31,
    WM_THEME_RELOAD = 0x32,
    WM_THEME_GET = 0x33,
    WM_CLIP_SET = 0x34,
    WM_CLIP_GET = 0x35,
    WM_SHOT = 0x36,
    WM_FULLSCREEN = 0x37,

    WM_WELCOME = 0x80,
    WM_REPLY = 0x81,
    WM_ERROR = 0x82,
    WM_CARD_EVENT = 0x90,
    WM_GEOMETRY = 0x91,
    WM_FOCUS = 0x92,
    WM_CLOSE_REQUESTED = 0x93,
    WM_LOST = 0x94,
    WM_POPUP_OUTSIDE = 0x95,
    WM_LIST_CLIENT = 0x96,
    WM_LIST_WINDOW = 0x97,
    WM_MENU = 0x98,
    WM_STATE = 0x99,
    WM_THEME = 0x9A,
    WM_THEME_CHANGED = 0x9B,
    WM_MENU_POPUP_DONE = 0x9C,
    WM_CLIP_DATA = 0x9D,
    WM_SHOT_DATA = 0x9E,
    WM_SCREEN = 0x9F,      // the screen size changed (payload: as WELCOME, version 0)
} wm_msg_type;

typedef struct {
    int16_t x, y;
    uint16_t w, h;
} wm_rect;

// One message, any type. Only the fields of its type are used.
typedef struct {
    uint8_t type;        // wm_msg_type
    uint16_t req;        // requests that get a REPLY; REPLY
    uint16_t id;         // the window or slot a message is about
    union {
        struct { uint8_t version; uint32_t pid; } hello;
        struct {
            wm_rect r;   // client part; x = y = WM_PLACE_AUTO: placed; w = h = 0: default size
            uint8_t background, flags;
            char title[WM_TITLE_MAX + 1];   // NUL-ended in the message, owner after it
            uint16_t owner;  // the window a modal dialog blocks; 0: none
        } create;
        wm_rect configure;   // client part
        char title[WM_TITLE_MAX + 1];      // WINDOW_TITLE
        bool on;                           // WINDOW_MOTION_SET; FOCUS: gained; FULLSCREEN (req): on/off
        struct {          // DRAW (id = window), UPLOAD (id = slot), CLIP_SET (id = type)
            uint8_t flags;    // WM_CHUNK_*
            uint32_t total;   // first message only: the batch's length
            const uint8_t *data;
            size_t len;
        } chunk;
        struct { uint8_t version; uint16_t width, height; uint8_t max_windows; } welcome;
        struct { const uint8_t *data; size_t len; } clip_data;   // CLIP_DATA (req): some clipboard bytes
        uint8_t shot_what;   // SHOT (req): WM_SHOT_SCREEN or WM_SHOT_WINDOW
        struct { const uint8_t *data; size_t len; } shot_data;   // SHOT_DATA (req): some FVB bytes
        struct { int16_t status; uint16_t value; } reply;
        struct { int16_t err; uint8_t msg_type; } error;   // id: the failed message's window/slot
        struct { const uint8_t *bytes; size_t len; } card;  // CARD_EVENT: the card's raw event
        wm_rect geometry;    // GEOMETRY: the client part on screen
        struct {
            uint32_t pid;
            uint8_t windows, fonts, in_fill;
            uint16_t images;
            uint32_t merged, dropped;
        } list_client;
        struct {          // MENU_SET (id = window): count items, packed (wm_menu_encode)
            uint16_t count;
            const uint8_t *items;
            size_t len;
        } menu_set;
        uint16_t menu_id;    // MENU (id = window): the item picked
        struct {          // MENU_POPUP (id = window): count items (wm_menu_encode) at (x, y)
            int16_t x, y;        // the window's client coordinates
            uint16_t count;
            const uint8_t *items;
            size_t len;
        } menu_popup;
        struct {          // MENU_POPUP_DONE (id = window): the popup menu closed
            uint8_t picked;      // 1: an item was picked, 0: dismissed
            uint16_t item;       // the item's id, when picked
        } popup_done;
        uint8_t state;       // WINDOW_STATE, STATE (id = window): WM_STATE_*
        struct {          // THEME: count colors, indexed by wm_color_role
            uint8_t count;
            uint8_t colors[WM_THEME_COLORS_MAX];
        } theme;
        struct {
            uint32_t owner;
            wm_rect r;           // client part on screen
            uint8_t flags;       // WM_LIST_*
            char title[WM_LIST_TITLE_MAX + 1];   // NUL-ended in the message, owner_window after it
            uint16_t owner_window;   // a dialog's owner (WINDOW_CREATE's owner); 0: none
        } list_window;
    };
} wm_msg;

// Write m into buf (max bytes). Returns the length, or -1 when it doesn't
// fit, the type is unknown, or a field is out of range (a title too long).
int wm_pack(const wm_msg *m, uint8_t *buf, size_t max);

// Read a message of n bytes. Returns 0, or -1 for an unknown type or a
// length that doesn't match the type's fields.
int wm_unpack(const uint8_t *buf, size_t n, wm_msg *m);

// One menu item (wm_menu_set in wm_client.h; MENU_SET's items).
typedef struct {
    uint8_t depth;          // 0 title, 1 item, 2 submenu item
    uint8_t flags;          // WM_MENU_SEPARATOR | WM_MENU_DISABLED | WM_MENU_CHECKED
    uint16_t id;            // comes back in WM_EV_MENU
    uint8_t mods;           // WM_MOD_SHIFT | WM_MOD_CTRL | WM_MOD_ALT | WM_MOD_SUPER
    uint32_t key;           // 0, a character, or WM_KEY_HID(code)
    const char *label;      // UTF-8 (NULL: empty)
} wm_menu_item;

// MENU_SET's item bytes: depth (u8), flags (u8), id (u16), mods (u8), key
// (u32), label (NUL-ended). Writes n items into buf: the length, or -1 when
// they don't fit in max bytes. Content isn't checked: the WM does that.
int wm_menu_encode(const wm_menu_item *items, size_t n, uint8_t *buf, size_t max);

// The item at *at in MENU_SET's item bytes (len of them), moving *at past
// it; its label points into the bytes. false when the bytes end mid-item.
bool wm_menu_decode(const uint8_t *items, size_t len, size_t *at, wm_menu_item *out);

// The type's name ("DRAW"), for logs; "?" when unknown.
const char *wm_msg_name(uint8_t type);

// Encode a forwarded card event (keyboard, mouse button, mouse motion,
// Expose) back into the card's own bytes, as fc_parser_feed reads them.
// Returns the length (at most FC_EVENT_MAX_SIZE), or -1 for other types.
int wm_card_encode(const FcEvent *ev, uint8_t *buf);
