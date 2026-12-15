// Card images as objects. An image allocates a slot, uploads its FVB bytes and
// keeps them to upload again when the card loses its images (kshell: UI_LOST).
// The image widget shows one; a shown image can't be freed.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "lui.h"
#include <wm_client.h>

#define IMAGE_META "ace.ui.image"
#define FILE_MAX (1024 * 1024)

typedef struct {
    int slot;                 // -1 once freed
    int w, h;
    int shown;                // image widgets showing it
    size_t len;
    unsigned char *bytes;     // the FVB file, for uploading again
} lui_image;

static const char images_key;   // registry: weak-keyed set of the live image userdata
static bool lost_done;          // uploaded already in this burst of LOST events

static lui_image *check_image(lua_State *L, int idx)
{
    return luaL_checkudata(L, idx, IMAGE_META);
}

static lui_image *check_live_image(lua_State *L, int idx)
{
    lui_image *im = check_image(L, idx);
    if (im->slot < 0)
        luaL_error(L, "ui: image was freed");
    return im;
}

// FVB: 'F' 'B', version, width and height (16 bits, little-endian), ...
static void parse_header(lua_State *L, const unsigned char *b, size_t n, int *w, int *h)
{
    if (n < 9 || b[0] != 'F' || b[1] != 'B')
        luaL_error(L, "ui.image: not an FVB image");
    *w = b[3] | b[4] << 8;
    *h = b[5] | b[6] << 8;
}

static void release(lui_image *im)
{
    if (im->slot >= 0)
        wm_image_free(im->slot);
    im->slot = -1;
    free(im->bytes);
    im->bytes = NULL;
}

static int image_gc(lua_State *L)
{
    release(check_image(L, 1));
    return 0;
}

// The whole file at path, into a buffer sized to it: 0, or an errno value
// (EFBIG over FILE_MAX). Raises nothing, so the open file can't leak.
static int read_file(const char *path, unsigned char **bytes, size_t *len)
{
    struct stat st;
    int fd = open(path, O_RDONLY), err = 0;
    size_t n = 0;
    unsigned char *buf = NULL;
    if (fd < 0)
        return errno;
    if (fstat(fd, &st) < 0) {
        err = errno;
    } else if (st.st_size > FILE_MAX) {
        err = EFBIG;
    } else if ((buf = malloc(st.st_size > 0 ? (size_t)st.st_size : 1)) == NULL) {
        err = ENOMEM;
    } else {
        while (n < (size_t)st.st_size) {
            ssize_t r = read(fd, buf + n, (size_t)st.st_size - n);
            if (r <= 0) {
                err = r < 0 ? errno : EIO;   // shorter than its size said
                break;
            }
            n += (size_t)r;
        }
    }
    close(fd);
    if (err) {
        free(buf);
        return err;
    }
    *bytes = buf;
    *len = n;
    return 0;
}

static int l_image(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "file");
    lua_getfield(L, 1, "data");
    const char *path = lua_isnil(L, -2) ? NULL : lui_arg_str(L, -2, "file");
    bool have_data = !lua_isnil(L, -1);
    if ((path == NULL) == !have_data)
        luaL_error(L, "ui.image: give either file or data");
    const char *d = NULL;
    size_t len = 0;
    if (have_data && (d = lua_tolstring(L, -1, &len)) == NULL)
        luaL_error(L, "ui.image: data must be a string");
    // The userdata first: from here on, an error raised frees the bytes and
    // the slot through its __gc.
    lui_image *im = lua_newuserdatauv(L, sizeof *im, 0);
    *im = (lui_image){ .slot = -1 };
    luaL_setmetatable(L, IMAGE_META);
    if (have_data) {
        if ((im->bytes = malloc(len > 0 ? len : 1)) == NULL)
            luaL_error(L, "ui.image: out of memory");
        memcpy(im->bytes, d, len);
    } else {
        int err = read_file(path, &im->bytes, &len);
        if (err == EFBIG)
            luaL_error(L, "ui.image: %s: larger than 1 MiB, the limit", path);
        if (err)
            luaL_error(L, "ui.image: %s: %s", path, strerror(err));
    }
    im->len = len;
    parse_header(L, im->bytes, len, &im->w, &im->h);
    lui_ensure_init(L, "ui.image");
    if ((im->slot = wm_image_alloc()) < 0)
        lui_fail(L, "image");
    if (wm_upload(im->slot, im->bytes, len) < 0)
        lui_fail(L, "image upload");
    lua_rawgetp(L, LUA_REGISTRYINDEX, &images_key);
    lua_pushvalue(L, -2);
    lua_pushboolean(L, 1);
    lua_rawset(L, -3);
    lua_pop(L, 1);
    return 1;
}

static int image_free(lua_State *L)
{
    lui_image *im = check_live_image(L, 1);
    if (im->shown > 0)
        luaL_error(L, "ui: image is shown by an image widget");
    release(im);
    return 0;
}

static int image_index(lua_State *L)
{
    lui_image *im = check_image(L, 1);
    const char *k = luaL_checkstring(L, 2);
    if (strcmp(k, "free") == 0) {
        lua_pushcfunction(L, image_free);
    } else if (strcmp(k, "w") == 0) {
        lua_pushinteger(L, im->w);
    } else if (strcmp(k, "h") == 0) {
        lua_pushinteger(L, im->h);
    } else if (strcmp(k, "slot") == 0) {
        lua_pushinteger(L, im->slot);
    } else {
        return luaL_error(L, "ui: no property '%s' in image", k);
    }
    return 1;
}

static void clear_lost(int id, void *user)
{
    (void)id;
    (void)user;
    lost_done = false;
}

// The card's images are gone: every live one goes up again, once per burst of LOST events.
void lui_images_lost(lua_State *L)
{
    if (lost_done)
        return;
    lost_done = true;
    ui_timer(0, false, clear_lost, NULL);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &images_key);
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        lui_image *im = lua_touserdata(L, -2);
        if (im->slot >= 0 && wm_upload(im->slot, im->bytes, im->len) < 0)
            fprintf(stderr, "ui: image %d: upload again: %s\n", im->slot, strerror(errno));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

void lui_image_unshow(lua_State *L, int idx)
{
    lui_image *im = luaL_testudata(L, idx, IMAGE_META);
    if (im != NULL && im->shown > 0)
        im->shown--;
}

// ---- The image widget ---------------------------------------------------------------------------

static ui_widget *create_image(lua_State *L, ui_widget *parent, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_image_new(parent, x, y, w, h, -1, 0, 0);
}

static int get_image(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "image");
    return 1;
}

static void set_image(lua_State *L, lui_obj *o, int v)
{
    lui_image *im = lua_isnil(L, v) ? NULL : check_live_image(L, v);
    if (ui_image_set(o->w, im != NULL ? im->slot : -1, im != NULL ? im->w : 0,
                     im != NULL ? im->h : 0) < 0)
        lui_fail(L, "image");
    lui_shadow_get(L, "image");
    lui_image_unshow(L, -1);
    lua_pop(L, 1);
    if (im != NULL)
        im->shown++;
    lua_pushvalue(L, v);
    lui_shadow_set(L, "image");
}

static int get_frame(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "frame");
    lua_pushboolean(L, lua_toboolean(L, -1));
    return 1;
}

static void set_frame(lua_State *L, lui_obj *o, int v)
{
    bool on = lui_arg_bool(L, v, "frame");
    if (ui_image_set_frame(o->w, on) < 0)
        lui_fail(L, "frame");
    lua_pushboolean(L, on);
    lui_shadow_set(L, "frame");
}

static const lui_prop image_props[] = {
    { "image", get_image, set_image }, { "frame", get_frame, set_frame }, { NULL, NULL, NULL },
};

const lui_kind lui_kind_image = {
    .name = "image", .base = &lui_kind_common, .props = image_props, .create = create_image,
};

void lui_open_images(lua_State *L)
{
    if (luaL_newmetatable(L, IMAGE_META)) {
        lua_pushcfunction(L, image_index);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, image_gc);
        lua_setfield(L, -2, "__gc");
    }
    lua_pop(L, 1);
    lua_newtable(L);   // weak keys: an image nobody holds is freed by the GC
    lua_newtable(L);
    lua_pushstring(L, "k");
    lua_setfield(L, -2, "__mode");
    lua_setmetatable(L, -2);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &images_key);
    lua_pushcfunction(L, l_image);
    lua_setfield(L, -2, "image");
}
