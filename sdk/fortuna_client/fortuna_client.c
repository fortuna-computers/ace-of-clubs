#include "fortuna_client.h"

#include <assert.h>
#include <stdint.h>

enum {
    IDLE = 0xFF,
    INFO_SIZE = 22,
    ECHO_SIZE = 3,
    KEY_MIN_SIZE = 6,   // type, flags, window, key code, first byte of the character
    KEY_MAX_SIZE = 9,
    MOUSE_BUTTON_SIZE = 10,
    MOUSE_MOTION_SIZE = 14,
    EXPOSE_SIZE = 14,
    CONFIGURED_SIZE = 12,
    RESIZE_REQUESTED_SIZE = 12,
    FRAME_BUTTON_SIZE = 6,
    FOCUS_CHANGED_SIZE = 6,
    FRAME_SHOWN_SIZE = 6,
    ASPECT_CHANGED_SIZE = 3,
    SCREENSHOT_MIN_SIZE = 3,   // type, flags, length; then length bytes
};
static_assert(INFO_SIZE <= FC_EVENT_MAX_SIZE && ECHO_SIZE <= FC_EVENT_MAX_SIZE
              && KEY_MAX_SIZE <= FC_EVENT_MAX_SIZE && MOUSE_MOTION_SIZE <= FC_EVENT_MAX_SIZE
              && EXPOSE_SIZE <= FC_EVENT_MAX_SIZE
              && SCREENSHOT_MIN_SIZE + FC_SCREENSHOT_CHUNK_MAX <= FC_EVENT_MAX_SIZE);

static int put_bytes(uint8_t *buf, size_t max, const uint8_t *bytes, size_t n)
{
    if (buf == nullptr || max < n)
        return -1;
    for (size_t i = 0; i < n; i++)
        buf[i] = bytes[i];
    return (int)n;
}

int fc_info(uint8_t *buf, size_t max)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0x00 }, 1);
}

// Little-endian writers for the fixed part of a command.
static uint8_t *put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    return p + 2;
}

static uint8_t *put_i16(uint8_t *p, int16_t v)
{
    return put_u16(p, (uint16_t)v);
}

int fc_mode_switch(uint8_t *buf, size_t max, FcMode mode, FcResolution resolution)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0x01, (uint8_t)(mode << 4 | (resolution & 0x0F)) }, 2);
}

int fc_aspect_ratio(uint8_t *buf, size_t max, FcAspect aspect)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0x02, (uint8_t)aspect }, 2);
}

static uint8_t *put_u32(uint8_t *p, uint32_t v)
{
    p = put_u16(p, (uint16_t)v);
    return put_u16(p, (uint16_t)(v >> 16));
}

// Copies a variable-length payload after a fixed part of `head` bytes
// already written to buf; returns the total, or -1 if it doesn't fit.
static int put_payload(uint8_t *buf, size_t max, size_t head, const uint8_t *data, size_t n)
{
    if (n > (size_t)INT32_MAX - head || max < head + n || (data == nullptr && n > 0))
        return -1;
    for (size_t i = 0; i < n; i++)
        buf[head + i] = data[i];
    return (int)(head + n);
}

int fc_screenshot_start(uint8_t *buf, size_t max, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint8_t cmd[9] = { 0x03 };
    uint8_t *p = put_u16(&cmd[1], x);
    p = put_u16(p, y);
    p = put_u16(p, w);
    put_u16(p, h);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_screenshot_next(uint8_t *buf, size_t max)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0x04 }, 1);
}

int fc_upload_image(uint8_t *buf, size_t max, uint16_t slot, const uint8_t *fvb, uint32_t size)
{
    if (buf == nullptr || max < 7)
        return -1;
    buf[0] = 0x10;
    put_u32(put_u16(&buf[1], slot), size);
    return put_payload(buf, max, 7, fvb, size);
}

int fc_delete_image(uint8_t *buf, size_t max, uint16_t slot)
{
    uint8_t cmd[3] = { 0x12 };
    put_u16(&cmd[1], slot);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_upload_font(uint8_t *buf, size_t max, uint16_t slot, const uint8_t *fvf, uint32_t size)
{
    if (buf == nullptr || max < 7)
        return -1;
    buf[0] = 0x11;
    put_u32(put_u16(&buf[1], slot), size);
    return put_payload(buf, max, 7, fvf, size);
}

int fc_delete_font(uint8_t *buf, size_t max, uint16_t slot)
{
    uint8_t cmd[3] = { 0x13 };
    put_u16(&cmd[1], slot);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_text(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t font_slot, uint8_t fg,
            uint8_t bg, const char *utf8, uint16_t len)
{
    if (buf == nullptr || max < 11)
        return -1;
    buf[0] = 0x28;
    uint8_t *p = put_u16(put_i16(put_i16(&buf[1], x), y), font_slot);
    *p++ = fg;
    *p++ = bg;
    put_u16(p, len);
    return put_payload(buf, max, 11, (const uint8_t *)utf8, len);
}

int fc_image(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t slot)
{
    uint8_t cmd[7] = { 0x29 };
    put_u16(put_i16(put_i16(&cmd[1], x), y), slot);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_image_advanced(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t slot,
                      const FcImageOptions *opt)
{
    if (opt == nullptr)
        return -1;
    uint8_t cmd[16] = { 0x2A };
    uint8_t *p = put_u16(put_i16(put_i16(&cmd[1], x), y), slot);
    *p++ = (uint8_t)((opt->flip_h ? 1 : 0) | (opt->flip_v ? 2 : 0) | (opt->rotation & 3) << 2
                     | (opt->region ? 0x10 : 0));
    if (opt->region)
        p = put_u16(put_u16(put_u16(put_u16(p, opt->rx), opt->ry), opt->rw), opt->rh);
    return put_bytes(buf, max, cmd, (size_t)(p - cmd));
}

int fc_raw_pixels(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                  uint16_t height, const uint8_t *pixels)
{
    if (buf == nullptr || max < 9)
        return -1;
    buf[0] = 0x2B;
    put_u16(put_u16(put_i16(put_i16(&buf[1], x), y), width), height);
    return put_payload(buf, max, 9, pixels, (size_t)(width + 1) / 2 * height);
}

int fc_clear(uint8_t *buf, size_t max, uint8_t color)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0x20, color }, 2);
}

int fc_pixel(uint8_t *buf, size_t max, int16_t x, int16_t y, uint8_t color)
{
    uint8_t cmd[6] = { 0x21 };
    uint8_t *p = put_i16(&cmd[1], x);
    p = put_i16(p, y);
    *p = color;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_pixels(uint8_t *buf, size_t max, const FcPoint *points, uint16_t count, uint8_t color)
{
    size_t n = 4 + 4 * (size_t)count;
    if (buf == nullptr || (points == nullptr && count > 0) || max < n)
        return -1;
    buf[0] = 0x22;
    uint8_t *p = put_u16(&buf[1], count);
    *p++ = color;
    for (uint16_t i = 0; i < count; i++) {
        p = put_i16(p, points[i].x);
        p = put_i16(p, points[i].y);
    }
    return (int)n;
}

int fc_pixels_colored(uint8_t *buf, size_t max, const FcPixel *pixels, uint16_t count)
{
    size_t n = 3 + 5 * (size_t)count;
    if (buf == nullptr || (pixels == nullptr && count > 0) || max < n)
        return -1;
    buf[0] = 0x23;
    uint8_t *p = put_u16(&buf[1], count);
    for (uint16_t i = 0; i < count; i++) {
        p = put_i16(p, pixels[i].x);
        p = put_i16(p, pixels[i].y);
        *p++ = pixels[i].color;
    }
    return (int)n;
}

int fc_line(uint8_t *buf, size_t max, int16_t x0, int16_t y0, int16_t x1, int16_t y1,
            uint8_t color)
{
    uint8_t cmd[10] = { 0x24 };
    uint8_t *p = put_i16(&cmd[1], x0);
    p = put_i16(p, y0);
    p = put_i16(p, x1);
    p = put_i16(p, y1);
    *p = color;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_polyline(uint8_t *buf, size_t max, const FcPoint *points, uint16_t count,
                uint8_t color, bool filled)
{
    size_t n = 5 + 4 * (size_t)count;
    if (buf == nullptr || (points == nullptr && count > 0) || max < n)
        return -1;
    buf[0] = 0x25;
    uint8_t *p = put_u16(&buf[1], count);
    *p++ = color;
    *p++ = filled ? 1 : 0;
    for (uint16_t i = 0; i < count; i++) {
        p = put_i16(p, points[i].x);
        p = put_i16(p, points[i].y);
    }
    return (int)n;
}

int fc_circle(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t radius,
              uint8_t color, bool filled)
{
    uint8_t cmd[9] = { 0x26 };
    uint8_t *p = put_i16(&cmd[1], x);
    p = put_i16(p, y);
    p = put_u16(p, radius);
    *p++ = color;
    *p = filled ? 1 : 0;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width, uint16_t height,
            uint8_t color, bool filled)
{
    uint8_t cmd[11] = { 0x27 };
    uint8_t *p = put_i16(&cmd[1], x);
    p = put_i16(p, y);
    p = put_u16(p, width);
    p = put_u16(p, height);
    *p++ = color;
    *p = filled ? 1 : 0;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_dotted_line(uint8_t *buf, size_t max, int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                   uint8_t color)
{
    uint8_t cmd[10] = { 0x2F };
    uint8_t *p = put_i16(&cmd[1], x0);
    p = put_i16(p, y0);
    p = put_i16(p, x1);
    p = put_i16(p, y1);
    *p = color;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_dotted_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                   uint16_t height, uint8_t color)
{
    uint8_t cmd[10] = { 0x30 };
    uint8_t *p = put_i16(&cmd[1], x);
    p = put_i16(p, y);
    p = put_u16(p, width);
    p = put_u16(p, height);
    *p = color;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_bevel_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                  uint16_t height, uint8_t top_left, uint8_t bottom_right)
{
    uint8_t cmd[11] = { 0x31 };
    uint8_t *p = put_i16(&cmd[1], x);
    p = put_i16(p, y);
    p = put_u16(p, width);
    p = put_u16(p, height);
    *p++ = top_left;
    *p = bottom_right;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_swap(uint8_t *buf, size_t max)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0x2C }, 1);
}

int fc_show_fps(uint8_t *buf, size_t max, bool on)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0x2D, on ? 1 : 0 }, 2);
}

int fc_scroll(uint8_t *buf, size_t max, int16_t dx, int16_t dy, uint8_t color)
{
    uint8_t cmd[6] = { 0x2E };
    uint8_t *p = put_i16(&cmd[1], dx);
    p = put_i16(p, dy);
    *p = color;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_motion_events(uint8_t *buf, size_t max, uint16_t window, bool on)
{
    uint8_t cmd[4] = { 0x96 };
    uint8_t *p = put_u16(&cmd[1], window);
    *p = on ? 1 : 0;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_create_window(uint8_t *buf, size_t max, const FcWindow *window)
{
    uint8_t cmd[21] = { 0x90 };
    uint8_t *p = put_u16(&cmd[1], window->id);
    p = put_u16(p, (uint16_t)window->x);
    p = put_u16(p, (uint16_t)window->y);
    p = put_u16(p, window->w);
    p = put_u16(p, window->h);
    *p++ = window->background;
    *p++ = window->flags;
    p = put_u16(p, window->insets.top);
    p = put_u16(p, window->insets.left);
    p = put_u16(p, window->insets.bottom);
    put_u16(p, window->insets.right);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_destroy_window(uint8_t *buf, size_t max, uint16_t id)
{
    uint8_t cmd[3] = { 0x91 };
    put_u16(&cmd[1], id);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_configure_window(uint8_t *buf, size_t max, uint16_t id, int16_t x, int16_t y,
                        uint16_t w, uint16_t h)
{
    uint8_t cmd[11] = { 0x92 };
    uint8_t *p = put_u16(&cmd[1], id);
    p = put_u16(p, (uint16_t)x);
    p = put_u16(p, (uint16_t)y);
    p = put_u16(p, w);
    put_u16(p, h);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_set_target(uint8_t *buf, size_t max, uint16_t window, FcPart part)
{
    uint8_t cmd[4] = { 0x94 };
    uint8_t *p = put_u16(&cmd[1], window);
    *p = (uint8_t)part;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_set_focus(uint8_t *buf, size_t max, uint16_t id)
{
    uint8_t cmd[3] = { 0x93 };
    put_u16(&cmd[1], id);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_set_insets(uint8_t *buf, size_t max, uint16_t window, FcInsets insets)
{
    uint8_t cmd[11] = { 0x95 };
    uint8_t *p = put_u16(&cmd[1], window);
    p = put_u16(p, insets.top);
    p = put_u16(p, insets.left);
    p = put_u16(p, insets.bottom);
    put_u16(p, insets.right);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_define_zone_set(uint8_t *buf, size_t max, uint8_t set, const FcZone *zones,
                       uint8_t count)
{
    enum { ZONE_BYTES = 9 };
    size_t n = 3 + (size_t)count * ZONE_BYTES;
    if (buf == nullptr || max < n || (zones == nullptr && count > 0))
        return -1;
    buf[0] = 0x97;
    buf[1] = set;
    buf[2] = count;
    uint8_t *p = &buf[3];
    for (uint8_t i = 0; i < count; i++) {
        p = put_i16(p, zones[i].x1);
        p = put_i16(p, zones[i].y1);
        p = put_i16(p, zones[i].x2);
        p = put_i16(p, zones[i].y2);
        *p++ = zones[i].action;
    }
    return (int)n;
}

int fc_window_zone_set(uint8_t *buf, size_t max, uint16_t id, uint8_t set)
{
    uint8_t cmd[4] = { 0x98 };
    put_u16(&cmd[1], id);
    cmd[3] = set;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_set_background(uint8_t *buf, size_t max, uint16_t id, uint8_t color)
{
    uint8_t cmd[4] = { 0x99 };
    put_u16(&cmd[1], id);
    cmd[3] = color;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_set_clip(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t w, uint16_t h)
{
    uint8_t cmd[9] = { 0x9A };
    put_u16(&cmd[1], (uint16_t)x);
    put_u16(&cmd[3], (uint16_t)y);
    put_u16(&cmd[5], w);
    put_u16(&cmd[7], h);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_double_buffer(uint8_t *buf, size_t max, uint16_t id, bool on)
{
    uint8_t cmd[4] = { 0x9B };
    put_u16(&cmd[1], id);
    cmd[3] = on ? 1 : 0;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_swap_window(uint8_t *buf, size_t max, uint16_t id)
{
    uint8_t cmd[3] = { 0x9C };
    put_u16(&cmd[1], id);
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_frame_events(uint8_t *buf, size_t max, uint16_t window, bool on)
{
    uint8_t cmd[4] = { 0x9D };
    put_u16(&cmd[1], window);
    cmd[3] = on ? 1 : 0;
    return put_bytes(buf, max, cmd, sizeof cmd);
}

int fc_pointer(uint8_t *buf, size_t max, bool show)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0xF2, show ? 1 : 0 }, 2);
}

int fc_echo(uint8_t *buf, size_t max, uint8_t byte)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0xF3, byte }, 2);
}

int fc_demo(uint8_t *buf, size_t max)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0xF0 }, 1);
}

int fc_defragment(uint8_t *buf, size_t max)
{
    return put_bytes(buf, max, (const uint8_t[]){ 0xF4 }, 1);
}

// Length of a UTF-8 sequence from its first byte (an invalid one counts as
// a single byte and decodes to U+FFFD).
static size_t utf8_length(uint8_t first)
{
    if (first < 0x80)
        return 1;
    if (first >= 0xC0 && first < 0xE0)
        return 2;
    if (first >= 0xE0 && first < 0xF0)
        return 3;
    if (first >= 0xF0 && first < 0xF8)
        return 4;
    return 1;
}

static uint32_t utf8_decode(const uint8_t *p)
{
    switch (utf8_length(p[0])) {
    case 2:  return (uint32_t)(p[0] & 0x1F) << 6 | (p[1] & 0x3F);
    case 3:  return (uint32_t)(p[0] & 0x0F) << 12 | (uint32_t)(p[1] & 0x3F) << 6 | (p[2] & 0x3F);
    case 4:
        return (uint32_t)(p[0] & 0x07) << 18 | (uint32_t)(p[1] & 0x3F) << 12
               | (uint32_t)(p[2] & 0x3F) << 6 | (p[3] & 0x3F);
    default: return p[0] < 0x80 ? p[0] : 0xFFFD;
    }
}

// Total size of the event whose first `len` bytes (at least one) are in e;
// 0 = type not supported. A key event's size is only known from its sixth
// byte (the character's first): until then this asks for six.
static size_t event_size(const uint8_t *e, size_t len)
{
    switch (e[0]) {
    case FC_EV_KEYBOARD: return len < KEY_MIN_SIZE ? KEY_MIN_SIZE : 5 + utf8_length(e[5]);
    case FC_EV_MOUSE_BUTTON: return MOUSE_BUTTON_SIZE;
    case FC_EV_MOUSE_MOTION: return MOUSE_MOTION_SIZE;
    case FC_EV_INFO: return INFO_SIZE;
    case FC_EV_ECHO: return ECHO_SIZE;
    case FC_EV_EXPOSE: return EXPOSE_SIZE;
    case FC_EV_CONFIGURED: return CONFIGURED_SIZE;
    case FC_EV_RESIZE_REQUESTED: return RESIZE_REQUESTED_SIZE;
    case FC_EV_FRAME_BUTTON: return FRAME_BUTTON_SIZE;
    case FC_EV_FOCUS_CHANGED: return FOCUS_CHANGED_SIZE;
    case FC_EV_FRAME_SHOWN: return FRAME_SHOWN_SIZE;
    case FC_EV_ASPECT_CHANGED: return ASPECT_CHANGED_SIZE;
    case FC_EV_SCREENSHOT:
        // A length over the maximum is a broken stream: stop at the maximum.
        return len < SCREENSHOT_MIN_SIZE ? SCREENSHOT_MIN_SIZE
             : SCREENSHOT_MIN_SIZE + (e[2] < FC_SCREENSHOT_CHUNK_MAX ? e[2] : FC_SCREENSHOT_CHUNK_MAX);
    default:         return 0;
    }
}

static uint32_t get_u32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static void decode(const uint8_t *e, FcEvent *out)
{
    *out = (FcEvent){
        .type = (FcEventType)e[0],
        .pressed = (e[1] & 0x10) != 0,
        .modifiers = e[1] & 0x0F,
    };
    switch (out->type) {
    case FC_EV_INFO:
        out->info = (FcInfo){
            .protocol_version = e[2],
            .mode = e[3] >> 4,
            .resolution = e[3] & 0x0F,
            .total_memory = get_u32(&e[4]),
            .available_memory = get_u32(&e[8]),
            .largest_free_block = get_u32(&e[12]),
            .resolutions_single = e[16],
            .resolutions_double = e[17],
            .keyboard_connected = (e[18] & 1) != 0,
            .mouse_connected = (e[18] & 2) != 0,
            .output_type = (e[18] >> 2) & 7,
            .max_spi_clock_khz = get_u16(&e[19]),
            .max_windows = e[21],
            .window_double_buffer = (e[18] & 0x20) != 0,
        };
        break;
    case FC_EV_ECHO:
        out->echo = e[2];
        break;
    case FC_EV_KEYBOARD:
        out->window = get_u16(&e[2]);
        out->key = (FcKey){ .hid = e[4], .ch = utf8_decode(&e[5]) };
        break;
    case FC_EV_MOUSE_BUTTON:
        out->window = get_u16(&e[2]);
        out->part = (FcPart)e[4];
        out->mouse_button = (FcMouseButton){
            .button = e[5],
            .double_click = (e[1] & 0x20) != 0,
            .x = (int16_t)get_u16(&e[6]),
            .y = (int16_t)get_u16(&e[8]),
        };
        break;
    case FC_EV_MOUSE_MOTION:
        out->window = get_u16(&e[2]);
        out->part = (FcPart)e[4];
        out->mouse_motion = (FcMouseMotion){
            .x = (int16_t)get_u16(&e[5]),
            .y = (int16_t)get_u16(&e[7]),
            .dx = (int16_t)get_u16(&e[9]),
            .dy = (int16_t)get_u16(&e[11]),
            .buttons = e[13],
        };
        break;
    case FC_EV_EXPOSE:
        out->window = get_u16(&e[2]);
        out->part = (FcPart)e[4];
        out->expose = (FcExpose){
            .x = (int16_t)get_u16(&e[5]),
            .y = (int16_t)get_u16(&e[7]),
            .w = get_u16(&e[9]),
            .h = get_u16(&e[11]),
            .count = e[13],
        };
        break;
    case FC_EV_CONFIGURED:
        out->window = get_u16(&e[2]);
        out->configured = (FcConfigured){
            .x = (int16_t)get_u16(&e[4]),
            .y = (int16_t)get_u16(&e[6]),
            .w = get_u16(&e[8]),
            .h = get_u16(&e[10]),
        };
        break;
    case FC_EV_RESIZE_REQUESTED:
        out->window = get_u16(&e[2]);
        out->resize_requested = (FcResizeRequested){
            .x = (int16_t)get_u16(&e[4]),
            .y = (int16_t)get_u16(&e[6]),
            .w = get_u16(&e[8]),
            .h = get_u16(&e[10]),
        };
        break;
    case FC_EV_FRAME_BUTTON:
        out->window = get_u16(&e[2]);
        out->part = FC_PART_FRAME;
        out->frame_button = (FcFrameButton){ .button = e[4], .inside = e[5] != 0 };
        break;
    case FC_EV_FOCUS_CHANGED:
        out->window = get_u16(&e[2]);
        out->focus_changed = (FcFocusChanged){ .previous = get_u16(&e[4]) };
        break;
    case FC_EV_FRAME_SHOWN:
        out->window = get_u16(&e[2]);
        out->frame_shown = (FcFrameShown){ .vsync = get_u16(&e[4]) };
        break;
    case FC_EV_ASPECT_CHANGED:
        out->aspect = e[2] == FC_ASPECT_16_9 ? FC_ASPECT_16_9 : FC_ASPECT_4_3;
        break;
    case FC_EV_SCREENSHOT:
        out->screenshot.last = (e[1] & 0x40) != 0;
        out->screenshot.length = e[2] < FC_SCREENSHOT_CHUNK_MAX ? e[2] : FC_SCREENSHOT_CHUNK_MAX;
        for (int i = 0; i < out->screenshot.length; i++)
            out->screenshot.data[i] = e[3 + i];
        break;
    default:
        break;
    }
}

void fc_parser_init(FcParser *p)
{
    p->len = 0;
}

bool fc_parser_feed(FcParser *p, uint8_t byte, FcEvent *out)
{
    if (p->len == 0) {
        if (byte == IDLE)
            return false;
        if (event_size(&byte, 1) == 0) {
            *out = (FcEvent){ .type = FC_EV_ERROR, .error_byte = byte };
            return true;
        }
    }
    p->buf[p->len++] = byte;
    if (p->len < event_size(p->buf, p->len))
        return false;
    decode(p->buf, out);
    p->len = 0;
    return true;
}
