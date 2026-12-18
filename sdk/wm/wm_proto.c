// The window manager's messages: packing and unpacking (wm_proto.h).
// Plain C, host-tested (programs/wm/wm/test/test_wm_proto.c).
#include "wm_proto.h"

#include <string.h>

// ---- Byte writer and reader --------------------------------------------

typedef struct {
    uint8_t *p;
    size_t n, max;
    bool bad;
} writer;

static void put_bytes(writer *w, const void *src, size_t len)
{
    if (w->bad || len > w->max - w->n) {
        w->bad = true;
        return;
    }
    if (len > 0)
        memcpy(w->p + w->n, src, len);
    w->n += len;
}

static void put8(writer *w, uint8_t v)
{
    put_bytes(w, &v, 1);
}

static void put16(writer *w, uint16_t v)
{
    uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
    put_bytes(w, b, 2);
}

static void put32(writer *w, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    put_bytes(w, b, 4);
}

static void put_rect(writer *w, wm_rect r)
{
    put16(w, (uint16_t)r.x);
    put16(w, (uint16_t)r.y);
    put16(w, r.w);
    put16(w, r.h);
}

static void put_text(writer *w, const char *s, size_t max)
{
    size_t len = strlen(s);
    if (len > max)
        w->bad = true;
    else
        put_bytes(w, s, len);
}

typedef struct {
    const uint8_t *p;
    size_t n, at;
    bool bad;
} reader;

static const uint8_t *get_bytes(reader *r, size_t len)
{
    if (r->bad || len > r->n - r->at) {
        r->bad = true;
        return NULL;
    }
    const uint8_t *p = r->p + r->at;
    r->at += len;
    return p;
}

static uint8_t get8(reader *r)
{
    const uint8_t *p = get_bytes(r, 1);
    return p ? p[0] : 0;
}

static uint16_t get16(reader *r)
{
    const uint8_t *p = get_bytes(r, 2);
    return p ? (uint16_t)(p[0] | p[1] << 8) : 0;
}

static uint32_t get32(reader *r)
{
    const uint8_t *p = get_bytes(r, 4);
    return p ? (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24
             : 0;
}

static wm_rect get_rect(reader *r)
{
    wm_rect v;
    v.x = (int16_t)get16(r);
    v.y = (int16_t)get16(r);
    v.w = get16(r);
    v.h = get16(r);
    return v;
}

// The rest of the message as text (max bytes at most) into out.
static void get_text(reader *r, char *out, size_t max)
{
    size_t len = r->n - r->at;
    if (r->bad || len > max) {
        r->bad = true;
        out[0] = '\0';
        return;
    }
    memcpy(out, r->p + r->at, len);
    out[len] = '\0';
    r->at = r->n;
}

// A NUL-ended text of at most max bytes (the NUL not counted) into out.
static void get_cstr(reader *r, char *out, size_t max)
{
    out[0] = '\0';
    if (r->bad)
        return;
    const uint8_t *p = r->p + r->at, *nul = memchr(p, 0, r->n - r->at);
    size_t len = nul != NULL ? (size_t)(nul - p) : 0;
    if (nul == NULL || len > max) {
        r->bad = true;
        return;
    }
    memcpy(out, p, len);
    out[len] = '\0';
    r->at += len + 1;
}

// The rest of the message as data.
static void get_rest(reader *r, const uint8_t **data, size_t *len)
{
    *len = r->bad ? 0 : r->n - r->at;
    *data = r->p + r->at;
    r->at = r->n;
}

// ---- Messages ------------------------------------------------------------

int wm_pack(const wm_msg *m, uint8_t *buf, size_t max)
{
    writer w = { .p = buf, .max = max };
    put8(&w, m->type);
    switch (m->type) {
    case WM_HELLO:
        put8(&w, m->hello.version);
        put32(&w, m->hello.pid);
        break;
    case WM_WINDOW_CREATE:
        put16(&w, m->req);
        put_rect(&w, m->create.r);
        put8(&w, m->create.background);
        put8(&w, m->create.flags);
        put_text(&w, m->create.title, WM_TITLE_MAX);
        put8(&w, 0);
        put16(&w, m->create.owner);
        break;
    case WM_WINDOW_DESTROY:
    case WM_IMAGE_FREE:
    case WM_FONT_FREE:
    case WM_CLOSE_REQUESTED:
    case WM_POPUP_OUTSIDE:
        put16(&w, m->id);
        break;
    case WM_WINDOW_CONFIGURE:
        put16(&w, m->id);
        put_rect(&w, m->configure);
        break;
    case WM_WINDOW_TITLE:
        put16(&w, m->id);
        put_text(&w, m->title, WM_TITLE_MAX);
        break;
    case WM_WINDOW_MOTION_SET:
    case WM_FOCUS:
        put16(&w, m->id);
        put8(&w, m->on);
        break;
    case WM_DRAW:
    case WM_UPLOAD:
    case WM_CLIP_SET:
        if (m->type != WM_DRAW)
            put16(&w, m->req);
        put8(&w, m->chunk.flags);
        put16(&w, m->id);
        if (!(m->chunk.flags & WM_CHUNK_CONT))
            put32(&w, m->chunk.total);
        put_bytes(&w, m->chunk.data, m->chunk.len);
        break;
    case WM_IMAGE_ALLOC:
    case WM_FONT_ALLOC:
    case WM_SYNC:
    case WM_LIST:
    case WM_THEME_GET:
    case WM_CLIP_GET:
        put16(&w, m->req);
        break;
    case WM_CLIP_DATA:
        put16(&w, m->req);
        put_bytes(&w, m->clip_data.data, m->clip_data.len);
        break;
    case WM_SHOT:
        put16(&w, m->req);
        put8(&w, m->shot_what);
        break;
    case WM_FULLSCREEN:
        put16(&w, m->req);
        put16(&w, m->id);
        put8(&w, m->on);
        break;
    case WM_SHOT_DATA:
        put16(&w, m->req);
        put_bytes(&w, m->shot_data.data, m->shot_data.len);
        break;
    case WM_MENU_SET:
        put16(&w, m->id);
        put16(&w, m->menu_set.count);
        put_bytes(&w, m->menu_set.items, m->menu_set.len);
        break;
    case WM_MENU_POPUP:
        put16(&w, m->id);
        put16(&w, (uint16_t)m->menu_popup.x);
        put16(&w, (uint16_t)m->menu_popup.y);
        put16(&w, m->menu_popup.count);
        put_bytes(&w, m->menu_popup.items, m->menu_popup.len);
        break;
    case WM_MENU_POPUP_DONE:
        put16(&w, m->id);
        put8(&w, m->popup_done.picked);
        put16(&w, m->popup_done.item);
        break;
    case WM_THEME_RELOAD:
    case WM_THEME_CHANGED:
        break;
    case WM_THEME:
        if (m->theme.count > WM_THEME_COLORS_MAX)
            return -1;
        put8(&w, m->theme.count);
        put_bytes(&w, m->theme.colors, m->theme.count);
        break;
    case WM_MENU:
        put16(&w, m->id);
        put16(&w, m->menu_id);
        break;
    case WM_WINDOW_STATE:
    case WM_STATE:
        put16(&w, m->id);
        put8(&w, m->state);
        break;
    case WM_WELCOME:
    case WM_SCREEN:
        put8(&w, m->welcome.version);
        put16(&w, m->welcome.width);
        put16(&w, m->welcome.height);
        put8(&w, m->welcome.max_windows);
        break;
    case WM_REPLY:
        put16(&w, m->req);
        put16(&w, (uint16_t)m->reply.status);
        put16(&w, m->reply.value);
        break;
    case WM_ERROR:
        put16(&w, (uint16_t)m->error.err);
        put8(&w, m->error.msg_type);
        put16(&w, m->id);
        break;
    case WM_CARD_EVENT:
        if (m->card.len == 0 || m->card.len > FC_EVENT_MAX_SIZE)
            return -1;
        put_bytes(&w, m->card.bytes, m->card.len);
        break;
    case WM_GEOMETRY:
        put16(&w, m->id);
        put_rect(&w, m->geometry);
        break;
    case WM_LOST:
        break;
    case WM_LIST_CLIENT:
        put32(&w, m->list_client.pid);
        put8(&w, m->list_client.windows);
        put16(&w, m->list_client.images);
        put8(&w, m->list_client.fonts);
        put8(&w, m->list_client.in_fill);
        put32(&w, m->list_client.merged);
        put32(&w, m->list_client.dropped);
        break;
    case WM_LIST_WINDOW:
        put16(&w, m->id);
        put32(&w, m->list_window.owner);
        put_rect(&w, m->list_window.r);
        put8(&w, m->list_window.flags);
        put_text(&w, m->list_window.title, WM_LIST_TITLE_MAX);
        put8(&w, 0);
        put16(&w, m->list_window.owner_window);
        break;
    default:
        return -1;
    }
    return w.bad ? -1 : (int)w.n;
}

int wm_unpack(const uint8_t *buf, size_t n, wm_msg *m)
{
    reader r = { .p = buf, .n = n };
    memset(m, 0, sizeof *m);
    m->type = get8(&r);
    switch (m->type) {
    case WM_HELLO:
        m->hello.version = get8(&r);
        m->hello.pid = get32(&r);
        break;
    case WM_WINDOW_CREATE:
        m->req = get16(&r);
        m->create.r = get_rect(&r);
        m->create.background = get8(&r);
        m->create.flags = get8(&r);
        get_cstr(&r, m->create.title, WM_TITLE_MAX);
        m->create.owner = get16(&r);
        break;
    case WM_WINDOW_DESTROY:
    case WM_IMAGE_FREE:
    case WM_FONT_FREE:
    case WM_CLOSE_REQUESTED:
    case WM_POPUP_OUTSIDE:
        m->id = get16(&r);
        break;
    case WM_WINDOW_CONFIGURE:
        m->id = get16(&r);
        m->configure = get_rect(&r);
        break;
    case WM_WINDOW_TITLE:
        m->id = get16(&r);
        get_text(&r, m->title, WM_TITLE_MAX);
        break;
    case WM_WINDOW_MOTION_SET:
    case WM_FOCUS:
        m->id = get16(&r);
        m->on = get8(&r) != 0;
        break;
    case WM_DRAW:
    case WM_UPLOAD:
    case WM_CLIP_SET:
        if (m->type != WM_DRAW)
            m->req = get16(&r);
        m->chunk.flags = get8(&r);
        m->id = get16(&r);
        if (!(m->chunk.flags & WM_CHUNK_CONT))
            m->chunk.total = get32(&r);
        get_rest(&r, &m->chunk.data, &m->chunk.len);
        break;
    case WM_IMAGE_ALLOC:
    case WM_FONT_ALLOC:
    case WM_SYNC:
    case WM_LIST:
    case WM_THEME_GET:
    case WM_CLIP_GET:
        m->req = get16(&r);
        break;
    case WM_CLIP_DATA:
        m->req = get16(&r);
        get_rest(&r, &m->clip_data.data, &m->clip_data.len);
        break;
    case WM_SHOT:
        m->req = get16(&r);
        m->shot_what = get8(&r);
        break;
    case WM_FULLSCREEN:
        m->req = get16(&r);
        m->id = get16(&r);
        m->on = get8(&r) != 0;
        break;
    case WM_SHOT_DATA:
        m->req = get16(&r);
        get_rest(&r, &m->shot_data.data, &m->shot_data.len);
        break;
    case WM_MENU_SET:
        m->id = get16(&r);
        m->menu_set.count = get16(&r);
        get_rest(&r, &m->menu_set.items, &m->menu_set.len);
        break;
    case WM_MENU_POPUP:
        m->id = get16(&r);
        m->menu_popup.x = (int16_t)get16(&r);
        m->menu_popup.y = (int16_t)get16(&r);
        m->menu_popup.count = get16(&r);
        get_rest(&r, &m->menu_popup.items, &m->menu_popup.len);
        break;
    case WM_MENU_POPUP_DONE:
        m->id = get16(&r);
        m->popup_done.picked = get8(&r);
        m->popup_done.item = get16(&r);
        break;
    case WM_THEME_RELOAD:
    case WM_THEME_CHANGED:
        break;
    case WM_THEME: {
        m->theme.count = get8(&r);
        if (m->theme.count > WM_THEME_COLORS_MAX)
            return -1;
        const uint8_t *colors = get_bytes(&r, m->theme.count);
        if (colors != NULL)
            memcpy(m->theme.colors, colors, m->theme.count);
        break;
    }
    case WM_MENU:
        m->id = get16(&r);
        m->menu_id = get16(&r);
        break;
    case WM_WINDOW_STATE:
    case WM_STATE:
        m->id = get16(&r);
        m->state = get8(&r);
        break;
    case WM_WELCOME:
    case WM_SCREEN:
        m->welcome.version = get8(&r);
        m->welcome.width = get16(&r);
        m->welcome.height = get16(&r);
        m->welcome.max_windows = get8(&r);
        break;
    case WM_REPLY:
        m->req = get16(&r);
        m->reply.status = (int16_t)get16(&r);
        m->reply.value = get16(&r);
        break;
    case WM_ERROR:
        m->error.err = (int16_t)get16(&r);
        m->error.msg_type = get8(&r);
        m->id = get16(&r);
        break;
    case WM_CARD_EVENT:
        get_rest(&r, &m->card.bytes, &m->card.len);
        if (m->card.len == 0 || m->card.len > FC_EVENT_MAX_SIZE)
            return -1;
        break;
    case WM_GEOMETRY:
        m->id = get16(&r);
        m->geometry = get_rect(&r);
        break;
    case WM_LOST:
        break;
    case WM_LIST_CLIENT:
        m->list_client.pid = get32(&r);
        m->list_client.windows = get8(&r);
        m->list_client.images = get16(&r);
        m->list_client.fonts = get8(&r);
        m->list_client.in_fill = get8(&r);
        m->list_client.merged = get32(&r);
        m->list_client.dropped = get32(&r);
        break;
    case WM_LIST_WINDOW:
        m->id = get16(&r);
        m->list_window.owner = get32(&r);
        m->list_window.r = get_rect(&r);
        m->list_window.flags = get8(&r);
        get_cstr(&r, m->list_window.title, WM_LIST_TITLE_MAX);
        m->list_window.owner_window = get16(&r);
        break;
    default:
        return -1;
    }
    return r.bad || r.at != r.n ? -1 : 0;
}

const char *wm_msg_name(uint8_t type)
{
    static const struct { uint8_t type; const char *name; } names[] = {
        { WM_HELLO, "HELLO" },
        { WM_WINDOW_CREATE, "WINDOW_CREATE" },
        { WM_WINDOW_DESTROY, "WINDOW_DESTROY" },
        { WM_WINDOW_CONFIGURE, "WINDOW_CONFIGURE" },
        { WM_WINDOW_TITLE, "WINDOW_TITLE" },
        { WM_WINDOW_MOTION_SET, "WINDOW_MOTION" },
        { WM_DRAW, "DRAW" },
        { WM_IMAGE_ALLOC, "IMAGE_ALLOC" },
        { WM_IMAGE_FREE, "IMAGE_FREE" },
        { WM_FONT_ALLOC, "FONT_ALLOC" },
        { WM_FONT_FREE, "FONT_FREE" },
        { WM_UPLOAD, "UPLOAD" },
        { WM_SYNC, "SYNC" },
        { WM_LIST, "LIST" },
        { WM_MENU_SET, "MENU_SET" },
        { WM_WINDOW_STATE, "WINDOW_STATE" },
        { WM_MENU_POPUP, "MENU_POPUP" },
        { WM_THEME_RELOAD, "THEME_RELOAD" },
        { WM_THEME_GET, "THEME_GET" },
        { WM_WELCOME, "WELCOME" },
        { WM_REPLY, "REPLY" },
        { WM_ERROR, "ERROR" },
        { WM_CARD_EVENT, "CARD_EVENT" },
        { WM_GEOMETRY, "GEOMETRY" },
        { WM_FOCUS, "FOCUS" },
        { WM_CLOSE_REQUESTED, "CLOSE_REQUESTED" },
        { WM_LOST, "LOST" },
        { WM_POPUP_OUTSIDE, "POPUP_OUTSIDE" },
        { WM_LIST_CLIENT, "LIST_CLIENT" },
        { WM_LIST_WINDOW, "LIST_WINDOW" },
        { WM_MENU, "MENU" },
        { WM_STATE, "STATE" },
        { WM_THEME, "THEME" },
        { WM_THEME_CHANGED, "THEME_CHANGED" },
        { WM_MENU_POPUP_DONE, "MENU_POPUP_DONE" },
        { WM_CLIP_SET, "CLIP_SET" },
        { WM_CLIP_GET, "CLIP_GET" },
        { WM_CLIP_DATA, "CLIP_DATA" },
        { WM_SHOT, "SHOT" },
        { WM_SHOT_DATA, "SHOT_DATA" },
        { WM_SCREEN, "SCREEN" },
        { WM_FULLSCREEN, "FULLSCREEN" },
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (names[i].type == type)
            return names[i].name;
    }
    return "?";
}

// ---- Menu items ----------------------------------------------------------

int wm_menu_encode(const wm_menu_item *items, size_t n, uint8_t *buf, size_t max)
{
    writer w = { .p = buf, .max = max };
    for (size_t i = 0; i < n; i++) {
        const wm_menu_item *it = &items[i];
        const char *label = it->label != NULL ? it->label : "";
        put8(&w, it->depth);
        put8(&w, it->flags);
        put16(&w, it->id);
        put8(&w, it->mods);
        put32(&w, it->key);
        put_bytes(&w, label, strlen(label) + 1);
    }
    return w.bad ? -1 : (int)w.n;
}

bool wm_menu_decode(const uint8_t *items, size_t len, size_t *at, wm_menu_item *out)
{
    if (*at > len)
        return false;
    reader r = { .p = items, .n = len, .at = *at };
    out->depth = get8(&r);
    out->flags = get8(&r);
    out->id = get16(&r);
    out->mods = get8(&r);
    out->key = get32(&r);
    if (r.bad)
        return false;
    const uint8_t *end = memchr(items + r.at, '\0', len - r.at);
    if (end == NULL)
        return false;
    out->label = (const char *)(items + r.at);
    *at = (size_t)(end - items) + 1;
    return true;
}

// ---- Card events -----------------------------------------------------------

// ch as UTF-8 into w; 0 is one zero byte (no character).
static void put_utf8(writer *w, uint32_t ch)
{
    if (ch < 0x80) {
        put8(w, (uint8_t)ch);
    } else if (ch < 0x800) {
        put8(w, (uint8_t)(0xC0 | ch >> 6));
        put8(w, (uint8_t)(0x80 | (ch & 0x3F)));
    } else if (ch < 0x10000) {
        put8(w, (uint8_t)(0xE0 | ch >> 12));
        put8(w, (uint8_t)(0x80 | (ch >> 6 & 0x3F)));
        put8(w, (uint8_t)(0x80 | (ch & 0x3F)));
    } else {
        put8(w, (uint8_t)(0xF0 | ch >> 18));
        put8(w, (uint8_t)(0x80 | (ch >> 12 & 0x3F)));
        put8(w, (uint8_t)(0x80 | (ch >> 6 & 0x3F)));
        put8(w, (uint8_t)(0x80 | (ch & 0x3F)));
    }
}

int wm_card_encode(const FcEvent *ev, uint8_t *buf)
{
    writer w = { .p = buf, .max = FC_EVENT_MAX_SIZE };
    put8(&w, (uint8_t)ev->type);
    bool double_click = ev->type == FC_EV_MOUSE_BUTTON && ev->mouse_button.double_click;
    put8(&w, (uint8_t)((ev->pressed ? 0x10 : 0) | (double_click ? 0x20 : 0)
                       | (ev->modifiers & 0x0F)));
    put16(&w, ev->window);
    switch (ev->type) {
    case FC_EV_KEYBOARD:
        put8(&w, ev->key.hid);
        put_utf8(&w, ev->key.ch);
        break;
    case FC_EV_MOUSE_BUTTON:
        put8(&w, (uint8_t)ev->part);
        put8(&w, ev->mouse_button.button);
        put16(&w, (uint16_t)ev->mouse_button.x);
        put16(&w, (uint16_t)ev->mouse_button.y);
        break;
    case FC_EV_MOUSE_MOTION:
        put8(&w, (uint8_t)ev->part);
        put16(&w, (uint16_t)ev->mouse_motion.x);
        put16(&w, (uint16_t)ev->mouse_motion.y);
        put16(&w, (uint16_t)ev->mouse_motion.dx);
        put16(&w, (uint16_t)ev->mouse_motion.dy);
        put8(&w, ev->mouse_motion.buttons);
        break;
    case FC_EV_EXPOSE:
        put8(&w, (uint8_t)ev->part);
        put16(&w, (uint16_t)ev->expose.x);
        put16(&w, (uint16_t)ev->expose.y);
        put16(&w, ev->expose.w);
        put16(&w, ev->expose.h);
        put8(&w, ev->expose.count);
        break;
    case FC_EV_FRAME_SHOWN:
        put16(&w, ev->frame_shown.vsync);
        break;
    default:
        return -1;
    }
    return w.bad ? -1 : (int)w.n;
}
