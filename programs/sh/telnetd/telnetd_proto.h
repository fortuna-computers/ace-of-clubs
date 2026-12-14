// Server side of Telnet (RFC 854), without I/O (task 8.6a). Host-tested.
// Options: the server does ECHO and SGA and asks for NAWS and TTYPE; BINARY is
// accepted both ways. Any other option is refused.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Feed at most TELNETD_CHUNK bytes per call; a reply buffer of
// TELNETD_REPLY_MAX bytes is always enough for that.
#define TELNETD_CHUNK     256
#define TELNETD_REPLY_MAX (TELNETD_CHUNK * 2 + 16)
#define TELNETD_HELLO_MAX 12
#define TELNETD_TERM_MAX  31

typedef struct {
    uint8_t state, verb, after_cr;
    uint8_t sb[TELNETD_TERM_MAX + 2];   // subnegotiation being read
    uint8_t sb_len;
    uint8_t his, us;        // bit per option: the client does it / we do it
    uint8_t asked;          // bit per option: we already asked for it in the hello
    uint8_t ttype_sent;     // SB TTYPE SEND went out
    int has_term;           // term holds the client's first TTYPE answer
    char term[TELNETD_TERM_MAX + 1];
    int rows, cols;         // client's size (24x80 until NAWS arrives)
    int size_changed;       // a NAWS arrived since the caller last cleared this
} telnetd_proto_t;

void telnetd_proto_init(telnetd_proto_t *p);

// The four requests sent at connect: WILL ECHO, WILL SGA, DO NAWS, DO TTYPE.
// out needs TELNETD_HELLO_MAX bytes; the length is returned.
size_t telnetd_proto_hello(telnetd_proto_t *p, uint8_t *out);

// Client bytes in. Data (the keyboard: IAC IAC undone, CR LF and CR NUL folded
// to CR, IP/EC/EL turned into Ctrl-C, DEL, Ctrl-U) goes to data (at most n
// bytes), negotiation answers to reply. Lengths come back through the pointers.
void telnetd_from_net(telnetd_proto_t *p, const uint8_t *in, size_t n, uint8_t *data, size_t *data_len,
                      uint8_t *reply, size_t *reply_len);

// Pty bytes out, 0xFF doubled; out needs 2 * n bytes. (The pty already ends
// lines with CR LF: tty.c writes "\n" as "\r\n" for every backend.)
size_t telnetd_to_net(const uint8_t *in, size_t n, uint8_t *out);
