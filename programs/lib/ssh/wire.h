// SSH data types (RFC 4251 section 5) over caller buffers, bounds-checked
// (task 8.12a). Pure C, host-tested.
//
// A writer or reader that runs past its end sets its error flag and from then
// on writes nothing / reads zeros, so a caller builds or parses a whole
// message and checks the flag once at the end.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t len;
    bool error;   // a put did not fit
} wire_writer_t;

typedef struct {
    const uint8_t *p;
    size_t len;
    size_t pos;
    bool error;   // a get ran past the end, or a value was malformed
} wire_reader_t;

void wire_writer_init(wire_writer_t *w, uint8_t *buf, size_t cap);
void put_u8(wire_writer_t *w, uint8_t v);
void put_bool(wire_writer_t *w, bool v);
void put_u32(wire_writer_t *w, uint32_t v);
void put_u64(wire_writer_t *w, uint64_t v);
void put_bytes(wire_writer_t *w, const void *p, size_t n);   // raw, no length
void put_string(wire_writer_t *w, const void *p, size_t n);
void put_cstring(wire_writer_t *w, const char *s);
// An unsigned big-endian number of n bytes as an mpint: leading zeros
// stripped, a 0x00 byte added when the top bit is set, zero is empty.
void put_mpint_be(wire_writer_t *w, const uint8_t *bytes, size_t n);

void wire_reader_init(wire_reader_t *r, const void *p, size_t len);
uint8_t get_u8(wire_reader_t *r);
bool get_bool(wire_reader_t *r);
uint32_t get_u32(wire_reader_t *r);
// Points *p into the reader's buffer (no copy); on error *p = "" and *n = 0.
void get_string(wire_reader_t *r, const uint8_t **p, size_t *n);
// A string copied into out (size cap, NUL-terminated). Error when it does not
// fit or holds a NUL byte; out is then "".
void get_cstring(wire_reader_t *r, char *out, size_t cap);

// Name-lists (comma-separated, RFC 4251 section 5).
// True when list (n bytes) holds name exactly.
bool namelist_has(const char *list, size_t n, const char *name);
// The first name of the client's list that the server's list has (RFC 4253
// 7.1: the client's order wins), copied into out; false when none is common
// or it does not fit.
bool namelist_first_common(const char *client, size_t client_n,
                           const char *server, size_t server_n,
                           char *out, size_t cap);
