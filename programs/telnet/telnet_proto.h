// Telnet (RFC 854) protocol, without I/O (task 8.9). Host-tested.
// The client is passive: it only answers the server's option requests.
// Supported options: ECHO (server side), SGA, BINARY, TTYPE, NAWS.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Input and reply sizes: feed at most TELNET_CHUNK bytes per call; a reply
// buffer of TELNET_REPLY_MAX bytes is always enough for that.
#define TELNET_CHUNK     256
#define TELNET_REPLY_MAX (TELNET_CHUNK * 8 + 64)

#define TELNET_QUIT_KEY  0x1D   // Ctrl-]

typedef struct {
    uint8_t state;      // parser state
    uint8_t verb;       // WILL/WONT/DO/DONT being read
    uint8_t after_cr;   // the last data byte was CR
    uint8_t sb[16];     // subnegotiation being read
    uint8_t sb_len;
    uint8_t his;        // bit per option: the server does it (WILL accepted)
    uint8_t us;         // bit per option: we do it (DO accepted)
    uint8_t ttype_next; // next TTYPE name to send
    int rows, cols;     // terminal size, sent with NAWS
} telnet_t;

void telnet_init(telnet_t *t, int rows, int cols);

// Server bytes in. Data for the terminal goes to data (at most n bytes),
// answers for the server to reply (at most TELNET_REPLY_MAX). Both lengths
// come back through the pointers.
void telnet_from_net(telnet_t *t, const uint8_t *in, size_t n, uint8_t *data, size_t *data_len, uint8_t *reply,
                     size_t *reply_len);

// Keyboard bytes in (at most TELNET_CHUNK), bytes for the server out (at most
// 2 * n). raw: Enter arrives as CR; otherwise as LF; either way it goes as
// CR LF. A TELNET_QUIT_KEY ends the input: the bytes before it are returned
// and *quit is set (1), the rest is dropped.
size_t telnet_from_user(const uint8_t *in, size_t n, int raw, uint8_t *out, int *quit);

// The terminal size changed (or is first known): the NAWS subnegotiation to
// send if the server asked for it and the size differs, else 0 bytes.
// out needs 16 bytes.
size_t telnet_resize(telnet_t *t, int rows, int cols, uint8_t *out);

// 1 when the terminal should be raw (the server echoes), 0 for line mode.
int telnet_raw(const telnet_t *t);
