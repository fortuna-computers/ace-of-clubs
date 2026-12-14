// SSH data types (RFC 4251 section 5).
#include "wire.h"

#include <string.h>

void wire_writer_init(wire_writer_t *w, uint8_t *buf, size_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->error = false;
}

void put_bytes(wire_writer_t *w, const void *p, size_t n)
{
    if (w->error || n > w->cap - w->len) {
        w->error = true;
        return;
    }
    if (n > 0)
        memcpy(w->buf + w->len, p, n);
    w->len += n;
}

void put_u8(wire_writer_t *w, uint8_t v)
{
    put_bytes(w, &v, 1);
}

void put_bool(wire_writer_t *w, bool v)
{
    put_u8(w, v ? 1 : 0);
}

void put_u32(wire_writer_t *w, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    put_bytes(w, b, 4);
}

void put_u64(wire_writer_t *w, uint64_t v)
{
    uint8_t b[8];
    for (int i = 0; i < 8; i++)
        b[i] = (uint8_t)(v >> (56 - 8 * i));
    put_bytes(w, b, 8);
}

void put_string(wire_writer_t *w, const void *p, size_t n)
{
    if (n > UINT32_MAX) {
        w->error = true;
        return;
    }
    put_u32(w, (uint32_t)n);
    put_bytes(w, p, n);
}

void put_cstring(wire_writer_t *w, const char *s)
{
    put_string(w, s, strlen(s));
}

void put_mpint_be(wire_writer_t *w, const uint8_t *bytes, size_t n)
{
    while (n > 0 && bytes[0] == 0) {
        bytes++;
        n--;
    }
    bool pad = n > 0 && (bytes[0] & 0x80);
    put_u32(w, (uint32_t)(n + pad));
    if (pad)
        put_u8(w, 0);
    put_bytes(w, bytes, n);
}

void wire_reader_init(wire_reader_t *r, const void *p, size_t len)
{
    r->p = p;
    r->len = len;
    r->pos = 0;
    r->error = false;
}

// The next n bytes, or NULL (and the error flag) when they are not there.
static const uint8_t *take(wire_reader_t *r, size_t n)
{
    if (r->error || n > r->len - r->pos) {
        r->error = true;
        return NULL;
    }
    const uint8_t *p = r->p + r->pos;
    r->pos += n;
    return p;
}

uint8_t get_u8(wire_reader_t *r)
{
    const uint8_t *p = take(r, 1);
    return p ? p[0] : 0;
}

bool get_bool(wire_reader_t *r)
{
    return get_u8(r) != 0;
}

uint32_t get_u32(wire_reader_t *r)
{
    const uint8_t *p = take(r, 4);
    return p ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3] : 0;
}

void get_string(wire_reader_t *r, const uint8_t **p, size_t *n)
{
    uint32_t len = get_u32(r);
    const uint8_t *s = take(r, len);
    *p = s ? s : (const uint8_t *)"";
    *n = s ? len : 0;
}

void get_cstring(wire_reader_t *r, char *out, size_t cap)
{
    const uint8_t *p;
    size_t n;
    get_string(r, &p, &n);
    if (cap > 0)
        out[0] = '\0';
    if (r->error)
        return;
    if (n >= cap || memchr(p, 0, n) != NULL) {
        r->error = true;
        return;
    }
    memcpy(out, p, n);
    out[n] = '\0';
}

bool namelist_has(const char *list, size_t n, const char *name)
{
    size_t name_n = strlen(name);
    size_t start = 0;
    for (size_t i = 0; i <= n; i++) {
        if (i == n || list[i] == ',') {
            if (i - start == name_n && memcmp(list + start, name, name_n) == 0)
                return true;
            start = i + 1;
        }
    }
    return false;
}

bool namelist_first_common(const char *client, size_t client_n,
                           const char *server, size_t server_n,
                           char *out, size_t cap)
{
    size_t start = 0;
    for (size_t i = 0; i <= client_n; i++) {
        if (i < client_n && client[i] != ',')
            continue;
        size_t len = i - start;
        if (len > 0 && len < cap) {
            memcpy(out, client + start, len);
            out[len] = '\0';
            if (namelist_has(server, server_n, out))
                return true;
        }
        start = i + 1;
    }
    if (cap > 0)
        out[0] = '\0';
    return false;
}
