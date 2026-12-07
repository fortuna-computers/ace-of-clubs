// The window manager's protocol (task 9.0.3): the messages GUI programs
// (clients) and the window manager (programs/wm) exchange over POSIX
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

#define WM_PROTO_VERSION 1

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

// LIST_WINDOW flags.
#define WM_LIST_POPUP 0x01
#define WM_LIST_FOCUSED 0x02
#define WM_LIST_MOTION 0x04

// Data bytes that fit in one DRAW or UPLOAD message after its header.
#define WM_DRAW_FIRST_DATA (WM_OUT_MSGSIZE - 8)
#define WM_DRAW_CONT_DATA (WM_OUT_MSGSIZE - 4)
#define WM_UPLOAD_FIRST_DATA (WM_OUT_MSGSIZE - 10)
#define WM_UPLOAD_CONT_DATA (WM_OUT_MSGSIZE - 6)

typedef enum {
    WM_HELLO = 0x01,

    WM_WINDOW_CREATE = 0x10,
    WM_WINDOW_DESTROY = 0x11,
    WM_WINDOW_CONFIGURE = 0x12,
    WM_WINDOW_TITLE = 0x13,
    WM_WINDOW_MOTION_SET = 0x14,
    WM_DRAW = 0x18,
    WM_IMAGE_ALLOC = 0x20,
    WM_IMAGE_FREE = 0x21,
    WM_FONT_ALLOC = 0x22,
    WM_FONT_FREE = 0x23,
    WM_UPLOAD = 0x24,
    WM_SYNC = 0x30,
    WM_LIST = 0x31,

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
            char title[WM_TITLE_MAX + 1];
        } create;
        wm_rect configure;   // client part
        char title[WM_TITLE_MAX + 1];      // WINDOW_TITLE
        bool on;                           // WINDOW_MOTION_SET; FOCUS: gained
        struct {          // DRAW (id = window), UPLOAD (id = slot)
            uint8_t flags;    // WM_CHUNK_*
            uint32_t total;   // first message only: the batch's length
            const uint8_t *data;
            size_t len;
        } chunk;
        struct { uint8_t version; uint16_t width, height; uint8_t max_windows; } welcome;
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
        struct {
            uint32_t owner;
            wm_rect r;           // client part on screen
            uint8_t flags;       // WM_LIST_*
            char title[WM_LIST_TITLE_MAX + 1];
        } list_window;
    };
} wm_msg;

// Write m into buf (max bytes). Returns the length, or -1 when it doesn't
// fit, the type is unknown, or a field is out of range (a title too long).
int wm_pack(const wm_msg *m, uint8_t *buf, size_t max);

// Read a message of n bytes. Returns 0, or -1 for an unknown type or a
// length that doesn't match the type's fields.
int wm_unpack(const uint8_t *buf, size_t n, wm_msg *m);

// The type's name ("DRAW"), for logs; "?" when unknown.
const char *wm_msg_name(uint8_t type);

// Encode a forwarded card event (keyboard, mouse button, mouse motion,
// Expose) back into the card's own bytes, as fc_parser_feed reads them.
// Returns the length (at most FC_EVENT_MAX_SIZE), or -1 for other types.
int wm_card_encode(const FcEvent *ev, uint8_t *buf);
