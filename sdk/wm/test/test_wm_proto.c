// Host unit tests for the window manager's messages (wm_proto.c). Run with
// `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "wm_proto.h"

static uint8_t buf[WM_OUT_MSGSIZE];

// m packed, then unpacked into *out; returns the packed length.
static int round_trip(const wm_msg *m, wm_msg *out)
{
    int n = wm_pack(m, buf, sizeof buf);
    assert(n > 0);
    assert(wm_unpack(buf, (size_t)n, out) == 0);
    assert(out->type == m->type);
    return n;
}

static void test_requests_round_trip(void)
{
    wm_msg m = { .type = WM_HELLO, .hello = { .version = WM_PROTO_VERSION, .pid = 1234567 } }, o;
    assert(round_trip(&m, &o) == 6);
    assert(o.hello.version == WM_PROTO_VERSION && o.hello.pid == 1234567);

    m = (wm_msg){ .type = WM_WINDOW_CREATE, .req = 7,
                  .create = { .r = { WM_PLACE_AUTO, -5, 300, 200 }, .background = 255,
                              .flags = WM_WINDOW_MOTION | WM_WINDOW_POPUP } };
    strcpy(m.create.title, "héllo");
    assert(round_trip(&m, &o) == 16 + (int)strlen("héllo"));
    assert(o.req == 7 && o.create.r.x == WM_PLACE_AUTO && o.create.r.y == -5);
    assert(o.create.r.w == 300 && o.create.r.h == 200 && o.create.background == 255);
    assert(o.create.flags == 3 && strcmp(o.create.title, "héllo") == 0);

    m = (wm_msg){ .type = WM_WINDOW_CONFIGURE, .id = 65535, .configure = { 1, 2, 3, 4 } };
    assert(round_trip(&m, &o) == 11);
    assert(o.id == 65535 && o.configure.x == 1 && o.configure.h == 4);

    m = (wm_msg){ .type = WM_WINDOW_MOTION_SET, .id = 3, .on = true };
    round_trip(&m, &o);
    assert(o.id == 3 && o.on);

    m = (wm_msg){ .type = WM_SYNC, .req = 0xBEEF };
    assert(round_trip(&m, &o) == 3 && o.req == 0xBEEF);
}

static void test_chunks_round_trip(void)
{
    static const uint8_t data[] = { 0x20, 0x05, 0xFF };
    wm_msg m = { .type = WM_DRAW, .id = 9,
                 .chunk = { .flags = WM_CHUNK_MORE, .total = 100000, .data = data, .len = 3 } }, o;
    assert(round_trip(&m, &o) == 8 + 3);
    assert(o.id == 9 && o.chunk.flags == WM_CHUNK_MORE && o.chunk.total == 100000);
    assert(o.chunk.len == 3 && memcmp(o.chunk.data, data, 3) == 0);

    m.chunk.flags = WM_CHUNK_CONT;   // the last continuation: no total
    assert(round_trip(&m, &o) == 4 + 3);
    assert(o.chunk.total == 0 && o.chunk.len == 3);

    m = (wm_msg){ .type = WM_UPLOAD, .req = 2, .id = 1023,
                  .chunk = { .total = 3, .data = data, .len = 3 } };
    assert(round_trip(&m, &o) == 10 + 3);
    assert(o.req == 2 && o.id == 1023 && o.chunk.total == 3);

    // A full message of data fits exactly.
    static uint8_t big[WM_DRAW_FIRST_DATA];
    m = (wm_msg){ .type = WM_DRAW, .id = 1, .chunk = { .total = sizeof big, .data = big, .len = sizeof big } };
    assert(wm_pack(&m, buf, sizeof buf) == WM_OUT_MSGSIZE);
    m.chunk.len++;
    assert(wm_pack(&m, buf, sizeof buf) == -1);
}

static void test_events_round_trip(void)
{
    wm_msg m = { .type = WM_WELCOME, .welcome = { 1, 640, 480, 32 } }, o;
    assert(round_trip(&m, &o) == 7);
    assert(o.welcome.width == 640 && o.welcome.height == 480 && o.welcome.max_windows == 32);

    m = (wm_msg){ .type = WM_REPLY, .req = 5, .reply = { .status = -1, .value = 1023 } };
    round_trip(&m, &o);
    assert(o.req == 5 && o.reply.status == -1 && o.reply.value == 1023);

    m = (wm_msg){ .type = WM_ERROR, .id = 4, .error = { .err = 1, .msg_type = WM_DRAW } };
    round_trip(&m, &o);
    assert(o.id == 4 && o.error.err == 1 && o.error.msg_type == WM_DRAW);

    m = (wm_msg){ .type = WM_LOST };
    assert(round_trip(&m, &o) == 1);

    m = (wm_msg){ .type = WM_LIST_WINDOW, .id = 2,
                  .list_window = { .owner = 77, .r = { -1, 2, 3, 4 }, .flags = WM_LIST_FOCUSED } };
    memset(m.list_window.title, 'a', WM_LIST_TITLE_MAX);
    assert(round_trip(&m, &o) <= WM_IN_MSGSIZE);
    assert(o.list_window.owner == 77 && o.list_window.r.x == -1 && strlen(o.list_window.title) == 40);

    m = (wm_msg){ .type = WM_LIST_CLIENT,
                  .list_client = { 99, 2, 1, 3, 1000, 70000, 5 } };
    round_trip(&m, &o);
    assert(o.list_client.pid == 99 && o.list_client.windows == 2 && o.list_client.fonts == 1);
    assert(o.list_client.in_fill == 3 && o.list_client.images == 1000);
    assert(o.list_client.merged == 70000 && o.list_client.dropped == 5);
}

static void test_bad_messages(void)
{
    wm_msg m = { .type = WM_WINDOW_TITLE, .id = 1 }, o;
    memset(m.title, 'x', WM_TITLE_MAX);
    assert(wm_pack(&m, buf, sizeof buf) == 3 + WM_TITLE_MAX);
    buf[3 + WM_TITLE_MAX] = 'x';   // one byte too many
    assert(wm_unpack(buf, 3 + WM_TITLE_MAX + 1, &o) == -1);

    m = (wm_msg){ .type = WM_SYNC, .req = 1 };
    int n = wm_pack(&m, buf, sizeof buf);
    assert(wm_unpack(buf, (size_t)n - 1, &o) == -1);   // short
    assert(wm_unpack(buf, (size_t)n + 1, &o) == -1);   // long
    assert(wm_pack(&m, buf, 2) == -1);                 // no room

    uint8_t unknown[] = { 0x55, 0 };
    assert(wm_unpack(unknown, 2, &o) == -1);
    assert(wm_unpack(unknown, 0, &o) == -1);
    m = (wm_msg){ .type = 0x55 };
    assert(wm_pack(&m, buf, sizeof buf) == -1);
    assert(strcmp(wm_msg_name(WM_DRAW), "DRAW") == 0 && strcmp(wm_msg_name(0x55), "?") == 0);

    m = (wm_msg){ .type = WM_CARD_EVENT, .card = { .bytes = buf, .len = 0 } };
    assert(wm_pack(&m, buf, sizeof buf) == -1);
}

// Encoded card events read back the same through the card's parser.
static void check_card(const FcEvent *ev)
{
    uint8_t raw[FC_EVENT_MAX_SIZE];
    int n = wm_card_encode(ev, raw);
    assert(n > 0);
    FcParser p;
    fc_parser_init(&p);
    FcEvent got;
    for (int i = 0; i < n; i++)
        assert(fc_parser_feed(&p, raw[i], &got) == (i == n - 1));
    assert(got.type == ev->type && got.pressed == ev->pressed && got.modifiers == ev->modifiers);
    assert(got.window == ev->window);
    assert(memcmp(&got.key, &ev->key, sizeof ev->key) == 0 || ev->type != FC_EV_KEYBOARD);
}

static void test_card_events(void)
{
    FcEvent ev = { .type = FC_EV_KEYBOARD, .pressed = true, .modifiers = 3, .window = 300,
                   .key = { .hid = 4, .ch = 0x20AC } };   // €
    check_card(&ev);
    ev.key.ch = 0;
    check_card(&ev);

    // A "frame shown" event (task 9.17f1): the VSync count survives.
    ev = (FcEvent){ .type = FC_EV_FRAME_SHOWN, .window = 12, .frame_shown = { .vsync = 0xFFFE } };
    check_card(&ev);
    uint8_t shown[FC_EVENT_MAX_SIZE];
    FcParser sp;
    fc_parser_init(&sp);
    FcEvent sgot = { 0 };
    int sn = wm_card_encode(&ev, shown);
    for (int i = 0; i < sn; i++)
        fc_parser_feed(&sp, shown[i], &sgot);
    assert(sn == 6 && sgot.frame_shown.vsync == 0xFFFE);

    ev = (FcEvent){ .type = FC_EV_MOUSE_MOTION, .window = 5, .part = FC_PART_CLIENT,
                    .mouse_motion = { -3, 400, -20, 7, 1 } };
    uint8_t raw[FC_EVENT_MAX_SIZE];
    assert(wm_card_encode(&ev, raw) == 14);
    FcParser p;
    fc_parser_init(&p);
    FcEvent got;
    for (int i = 0; i < 14; i++)
        fc_parser_feed(&p, raw[i], &got);
    assert(got.mouse_motion.x == -3 && got.mouse_motion.y == 400 && got.mouse_motion.dx == -20);
    assert(got.mouse_motion.dy == 7 && got.mouse_motion.buttons == 1);

    ev = (FcEvent){ .type = FC_EV_MOUSE_BUTTON, .pressed = true, .window = 5,
                    .mouse_button = { .button = FC_BUTTON_RIGHT, .x = 10, .y = -10 } };
    assert(wm_card_encode(&ev, raw) == 10);
    // The double-click flag (card protocol 3) goes through.
    ev.mouse_button.double_click = true;
    assert(wm_card_encode(&ev, raw) == 10);
    fc_parser_init(&p);
    for (int i = 0; i < 10; i++)
        fc_parser_feed(&p, raw[i], &got);
    assert(got.mouse_button.double_click && got.mouse_button.x == 10 && got.mouse_button.y == -10);
    ev = (FcEvent){ .type = FC_EV_EXPOSE, .window = 5, .expose = { 1, 2, 3, 4, 0 } };
    assert(wm_card_encode(&ev, raw) == 14);
    ev = (FcEvent){ .type = FC_EV_ECHO };
    assert(wm_card_encode(&ev, raw) == -1);
}

// MENU_SET with n items labelled label: packed, unpacked, decoded back.
static void check_menu_set(size_t n, const char *label)
{
    static wm_menu_item items[300];
    static uint8_t bytes[WM_OUT_MSGSIZE];
    for (size_t i = 0; i < n; i++)
        items[i] = (wm_menu_item){ .depth = (uint8_t)(i == 0 ? 0 : 1), .flags = WM_MENU_CHECKED,
                                   .id = (uint16_t)(1000 + i), .mods = WM_MOD_CTRL,
                                   .key = WM_KEY_HID(0x3E), .label = label };
    int len = wm_menu_encode(items, n, bytes, WM_OUT_MSGSIZE - 5);
    assert(len == (int)(n * (WM_MENU_ITEM_FIXED + strlen(label) + 1)));
    wm_msg m = { .type = WM_MENU_SET, .id = 7,
                 .menu_set = { .count = (uint16_t)n, .items = bytes, .len = (size_t)len } }, o;
    assert(round_trip(&m, &o) == 5 + len);
    assert(o.id == 7 && o.menu_set.count == n && o.menu_set.len == (size_t)len);
    size_t at = 0;
    for (size_t i = 0; i < n; i++) {
        wm_menu_item it;
        assert(wm_menu_decode(o.menu_set.items, o.menu_set.len, &at, &it));
        assert(it.depth == items[i].depth && it.flags == WM_MENU_CHECKED && it.id == 1000 + i);
        assert(it.mods == WM_MOD_CTRL && it.key == WM_KEY_HID(0x3E) && strcmp(it.label, label) == 0);
    }
    assert(at == (size_t)len);
}

static void test_menus(void)
{
    check_menu_set(0, "");
    check_menu_set(1, "File");
    check_menu_set(200, "An item with a label of 30 b.");   // 29 + NUL: 39 bytes each

    // Past one message: the library's EMSGSIZE.
    static wm_menu_item items[220];
    static uint8_t bytes[WM_OUT_MSGSIZE];
    char label[40];
    memset(label, 'x', 36);
    label[36] = '\0';
    for (int i = 0; i < 220; i++)
        items[i] = (wm_menu_item){ .depth = 1, .label = label };
    assert(wm_menu_encode(items, 220, bytes, WM_OUT_MSGSIZE - 5) == -1);   // 220 x 46 > 8 KB
    items[0].label = NULL;   // an empty label
    assert(wm_menu_encode(items, 1, bytes, sizeof bytes) == WM_MENU_ITEM_FIXED + 1);

    // An item cut short.
    size_t at = 0;
    wm_menu_item it;
    assert(!wm_menu_decode(bytes, WM_MENU_ITEM_FIXED, &at, &it) && at == 0);
    at = WM_MENU_ITEM_FIXED + 5;       // an offset past the end
    assert(!wm_menu_decode(bytes, WM_MENU_ITEM_FIXED, &at, &it));
    at = 0;
    bytes[WM_MENU_ITEM_FIXED] = 'a';   // no NUL
    assert(!wm_menu_decode(bytes, WM_MENU_ITEM_FIXED + 1, &at, &it));

    wm_msg m = { .type = WM_MENU, .id = 3, .menu_id = 65000 }, o;
    assert(round_trip(&m, &o) == 5 && o.id == 3 && o.menu_id == 65000);
    m = (wm_msg){ .type = WM_THEME_RELOAD };
    assert(round_trip(&m, &o) == 1);
    assert(strcmp(wm_msg_name(WM_MENU_SET), "MENU_SET") == 0);

    m = (wm_msg){ .type = WM_LIST_WINDOW, .id = 2, .list_window = { .flags = WM_LIST_MENUS } };
    round_trip(&m, &o);
    assert(o.list_window.flags == WM_LIST_MENUS);
}

// Window states (task 9.1.3): WINDOW_STATE, STATE, the fixed flag, the
// LIST bits.
static void test_states(void)
{
    wm_msg m = { .type = WM_WINDOW_STATE, .id = 513, .state = WM_STATE_MAXIMIZED }, o;
    assert(round_trip(&m, &o) == 4 && o.id == 513 && o.state == WM_STATE_MAXIMIZED);
    m = (wm_msg){ .type = WM_STATE, .id = 7, .state = WM_STATE_MINIMIZED };
    assert(round_trip(&m, &o) == 4 && o.id == 7 && o.state == WM_STATE_MINIMIZED);
    m.state = 3;   // packed as it is: the WM checks the value
    assert(round_trip(&m, &o) == 4 && o.state == 3);
    assert(wm_pack(&m, buf, sizeof buf) == 4);
    assert(wm_unpack(buf, 3, &o) == -1);   // cut short
    assert(wm_unpack(buf, 4, &o) == 0);
    buf[4] = 0;
    assert(wm_unpack(buf, 5, &o) == -1);   // one byte too many
    assert(strcmp(wm_msg_name(WM_WINDOW_STATE), "WINDOW_STATE") == 0);
    assert(strcmp(wm_msg_name(WM_STATE), "STATE") == 0);

    m = (wm_msg){ .type = WM_WINDOW_CREATE, .create = { .flags = WM_WINDOW_FIXED } };
    round_trip(&m, &o);
    assert(o.create.flags == WM_WINDOW_FIXED);
    m = (wm_msg){ .type = WM_WINDOW_CREATE,
                  .create = { .flags = WM_WINDOW_DOUBLE | WM_WINDOW_FRAMES } };
    round_trip(&m, &o);
    assert(o.create.flags == (WM_WINDOW_DOUBLE | WM_WINDOW_FRAMES));
    m = (wm_msg){ .type = WM_LIST_WINDOW, .id = 2,
                  .list_window = { .flags = WM_LIST_MINIMIZED | WM_LIST_MAXIMIZED | WM_LIST_FIXED } };
    round_trip(&m, &o);
    assert(o.list_window.flags == 0x70);
}

// The theme (task 9.2.1): THEME_GET, THEME's color table, THEME_CHANGED.
static void test_theme(void)
{
    wm_msg m = { .type = WM_THEME_GET, .req = 77 }, o;
    assert(round_trip(&m, &o) == 3 && o.req == 77);
    m = (wm_msg){ .type = WM_THEME, .theme = { .count = WM_COLOR_COUNT } };
    for (int i = 0; i < WM_COLOR_COUNT; i++)
        m.theme.colors[i] = (uint8_t)(15 - i);
    assert(round_trip(&m, &o) == 2 + WM_COLOR_COUNT && o.theme.count == WM_COLOR_COUNT);
    assert(memcmp(o.theme.colors, m.theme.colors, WM_COLOR_COUNT) == 0);
    m.theme.count = 0;
    assert(round_trip(&m, &o) == 2 && o.theme.count == 0);
    m.theme.count = WM_THEME_COLORS_MAX + 1;
    assert(wm_pack(&m, buf, sizeof buf) == -1);
    m.theme.count = 3;
    assert(wm_pack(&m, buf, sizeof buf) == 5);
    assert(wm_unpack(buf, 4, &o) == -1);   // a color short
    buf[1] = WM_THEME_COLORS_MAX + 1;
    assert(wm_unpack(buf, 5, &o) == -1);   // a count past the table
    m = (wm_msg){ .type = WM_THEME_CHANGED };
    assert(round_trip(&m, &o) == 1);
    assert(strcmp(wm_msg_name(WM_THEME), "THEME") == 0);
    assert(strcmp(wm_msg_name(WM_THEME_GET), "THEME_GET") == 0);
    assert(strcmp(wm_msg_name(WM_THEME_CHANGED), "THEME_CHANGED") == 0);
}

// WM_SCREEN (task 16.46b): the screen's new size, as WELCOME's numbers.
static void test_screen(void)
{
    uint8_t buf[16];
    wm_msg m = { .type = WM_SCREEN, .welcome = { 0, 848, 480, 30 } }, o;
    assert(round_trip(&m, &o) == 7);
    assert(o.type == WM_SCREEN && o.welcome.width == 848 && o.welcome.height == 480);
    assert(o.welcome.max_windows == 30);
    assert(wm_pack(&m, buf, sizeof buf) == 7);
    assert(wm_unpack(buf, 6, &o) == -1);   // a short message is refused
    assert(strcmp(wm_msg_name(WM_SCREEN), "SCREEN") == 0);
}

// Popup menus (task 9.2.9): MENU_POPUP and MENU_POPUP_DONE.
static void test_popup_menu(void)
{
    wm_menu_item items[] = { { .depth = 0, .id = 1, .label = "Cut" },
                             { .depth = 0, .flags = WM_MENU_SEPARATOR },
                             { .depth = 0, .id = 2, .label = "More" },
                             { .depth = 1, .id = 3, .label = "Deeper" } };
    uint8_t bytes[256];
    int len = wm_menu_encode(items, 4, bytes, sizeof bytes);
    assert(len > 0);
    wm_msg m = { .type = WM_MENU_POPUP, .id = 9,
                 .menu_popup = { .x = -5, .y = 300, .count = 4, .items = bytes,
                                 .len = (size_t)len } }, o;
    assert(round_trip(&m, &o) == 9 + len);
    assert(o.id == 9 && o.menu_popup.x == -5 && o.menu_popup.y == 300);
    assert(o.menu_popup.count == 4 && o.menu_popup.len == (size_t)len);
    assert(memcmp(o.menu_popup.items, bytes, (size_t)len) == 0);
    assert(wm_unpack(buf, 8, &o) == -1);   // the count cut short

    m = (wm_msg){ .type = WM_MENU_POPUP_DONE, .id = 9, .popup_done = { .picked = 1, .item = 700 } };
    assert(round_trip(&m, &o) == 6);
    assert(o.id == 9 && o.popup_done.picked == 1 && o.popup_done.item == 700);
    assert(wm_unpack(buf, 5, &o) == -1);
    assert(strcmp(wm_msg_name(WM_MENU_POPUP), "MENU_POPUP") == 0);
    assert(strcmp(wm_msg_name(WM_MENU_POPUP_DONE), "MENU_POPUP_DONE") == 0);
}

// Modal windows (task 9.2.12a): WINDOW_CREATE's modal flag and owner,
// LIST_WINDOW's owner and modal bit.
static void test_modal(void)
{
    wm_msg m = { .type = WM_WINDOW_CREATE, .req = 3,
                 .create = { .r = { WM_PLACE_AUTO, WM_PLACE_AUTO, 200, 80 },
                             .flags = WM_WINDOW_MODAL | WM_WINDOW_FIXED, .owner = 513 } }, o;
    strcpy(m.create.title, "Ask");
    assert(round_trip(&m, &o) == 16 + 3);
    assert(o.create.flags == (WM_WINDOW_MODAL | WM_WINDOW_FIXED) && o.create.owner == 513);
    assert(strcmp(o.create.title, "Ask") == 0);
    m.create.owner = 0;   // no owner
    round_trip(&m, &o);
    assert(o.create.owner == 0);
    m.create.title[0] = '\0';
    assert(round_trip(&m, &o) == 16 && o.create.title[0] == '\0');

    // The old layout (protocol 5: the title runs to the end, no owner) is refused.
    strcpy(m.create.title, "Ask");
    int n = wm_pack(&m, buf, sizeof buf);
    assert(wm_unpack(buf, (size_t)n - 3, &o) == -1);   // no NUL, no owner
    assert(wm_unpack(buf, (size_t)n - 1, &o) == -1);   // owner cut short
    buf[n] = 0;
    assert(wm_unpack(buf, (size_t)n + 1, &o) == -1);   // a byte too many

    m = (wm_msg){ .type = WM_LIST_WINDOW, .id = 9,
                  .list_window = { .owner = 77, .flags = WM_LIST_MODAL, .owner_window = 4 } };
    memset(m.list_window.title, 'a', WM_LIST_TITLE_MAX);
    assert(round_trip(&m, &o) <= WM_IN_MSGSIZE);
    assert(o.list_window.owner_window == 4 && o.list_window.flags == WM_LIST_MODAL);
    assert(o.list_window.owner == 77 && strlen(o.list_window.title) == WM_LIST_TITLE_MAX);
}

// The clipboard (task 9.2.13): CLIP_SET chunked as UPLOAD, CLIP_GET, CLIP_DATA.
static void test_clip(void)
{
    static const uint8_t text[] = "héllo";
    wm_msg m = { .type = WM_CLIP_SET, .req = 5, .id = WM_CLIP_TEXT,
                 .chunk = { .flags = WM_CHUNK_MORE, .total = 70000, .data = text, .len = 6 } }, o;
    assert(round_trip(&m, &o) == 10 + 6);
    assert(o.req == 5 && o.id == WM_CLIP_TEXT && o.chunk.flags == WM_CHUNK_MORE);
    assert(o.chunk.total == 70000 && o.chunk.len == 6 && memcmp(o.chunk.data, text, 6) == 0);
    m.chunk.flags = WM_CHUNK_CONT;
    assert(round_trip(&m, &o) == 6 + 6 && o.chunk.total == 0);
    m = (wm_msg){ .type = WM_CLIP_SET, .req = 6, .id = 0 };   // total 0: clear
    assert(round_trip(&m, &o) == 10 && o.chunk.total == 0 && o.chunk.len == 0);

    m = (wm_msg){ .type = WM_CLIP_GET, .req = 0x1234 };
    assert(round_trip(&m, &o) == 3 && o.req == 0x1234);

    static uint8_t data[WM_CLIP_DATA_MAX];
    memset(data, 'x', sizeof data);
    m = (wm_msg){ .type = WM_CLIP_DATA, .req = 9, .clip_data = { data, sizeof data } };
    assert(round_trip(&m, &o) == WM_IN_MSGSIZE);
    assert(o.req == 9 && o.clip_data.len == WM_CLIP_DATA_MAX && memcmp(o.clip_data.data, data, sizeof data) == 0);
    m.clip_data.len = 0;
    assert(round_trip(&m, &o) == 3 && o.clip_data.len == 0);
    assert(wm_unpack(buf, 2, &o) == -1);   // req cut short

    assert(strcmp(wm_msg_name(WM_CLIP_SET), "CLIP_SET") == 0);
    assert(strcmp(wm_msg_name(WM_CLIP_GET), "CLIP_GET") == 0);
    assert(strcmp(wm_msg_name(WM_CLIP_DATA), "CLIP_DATA") == 0);
}

// Screenshots (task 12.3b): SHOT, then SHOT_DATA messages.
static void test_shot(void)
{
    wm_msg m = { .type = WM_SHOT, .req = 0x4321, .shot_what = WM_SHOT_WINDOW }, o;
    assert(round_trip(&m, &o) == 4 && o.req == 0x4321 && o.shot_what == WM_SHOT_WINDOW);
    assert(wm_unpack(buf, 3, &o) == -1);   // what missing

    static uint8_t data[WM_SHOT_DATA_MAX];
    for (size_t i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i * 7);
    m = (wm_msg){ .type = WM_SHOT_DATA, .req = 3, .shot_data = { data, sizeof data } };
    assert(round_trip(&m, &o) == WM_IN_MSGSIZE);
    assert(o.req == 3 && o.shot_data.len == WM_SHOT_DATA_MAX);
    assert(memcmp(o.shot_data.data, data, sizeof data) == 0);
    m.shot_data.len = 0;
    assert(round_trip(&m, &o) == 3 && o.shot_data.len == 0);
    assert(wm_unpack(buf, 2, &o) == -1);   // req cut short

    assert(strcmp(wm_msg_name(WM_SHOT), "SHOT") == 0);
    assert(strcmp(wm_msg_name(WM_SHOT_DATA), "SHOT_DATA") == 0);
}

// Full screen (task 9.17d): FULLSCREEN on and off.
static void test_fullscreen(void)
{
    wm_msg m = { .type = WM_FULLSCREEN, .req = 0x1234, .id = 0x0506, .on = true }, o;
    assert(round_trip(&m, &o) == 6 && o.req == 0x1234 && o.id == 0x0506 && o.on);
    m.on = false;
    assert(round_trip(&m, &o) == 6 && !o.on);
    assert(wm_unpack(buf, 5, &o) == -1);   // on missing
    assert(strcmp(wm_msg_name(WM_FULLSCREEN), "FULLSCREEN") == 0);
}

int main(void)
{
    test_requests_round_trip();
    test_chunks_round_trip();
    test_events_round_trip();
    test_bad_messages();
    test_card_events();
    test_menus();
    test_states();
    test_shot();
    test_fullscreen();
    test_theme();
    test_screen();
    test_popup_menu();
    test_modal();
    test_clip();
    printf("test_wm_proto: all passed\n");
    return 0;
}
