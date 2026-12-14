// Server side of Telnet (task 8.6a); see telnetd_proto.h.
#include "telnetd_proto.h"

#include <string.h>

enum { IAC = 255, DONT = 254, DO = 253, WONT = 252, WILL = 251, SB = 250, SE = 240 };
enum { CMD_IP = 244, CMD_EC = 247, CMD_EL = 248 };
enum { OPT_BINARY = 0, OPT_ECHO = 1, OPT_SGA = 3, OPT_TTYPE = 24, OPT_NAWS = 31 };
enum { TTYPE_IS = 0, TTYPE_SEND = 1 };
enum { ST_DATA, ST_IAC, ST_VERB, ST_SB, ST_SB_IAC };

// The options we know, in the order of the bits. What each side may do.
static const struct {
    uint8_t opt;
    uint8_t client_may;   // we accept WILL
    uint8_t we_may;       // we accept DO
} options[] = {
    { OPT_BINARY, 1, 1 }, { OPT_ECHO, 0, 1 }, { OPT_SGA, 0, 1 }, { OPT_TTYPE, 1, 0 }, { OPT_NAWS, 1, 0 },
};
#define NOPTIONS (sizeof options / sizeof options[0])

static int slot(uint8_t opt)
{
    for (size_t i = 0; i < NOPTIONS; i++)
        if (options[i].opt == opt)
            return (int)i;
    return -1;
}

static uint8_t bit(uint8_t opt)
{
    return (uint8_t)(1u << slot(opt));
}

void telnetd_proto_init(telnetd_proto_t *p)
{
    memset(p, 0, sizeof *p);
    p->rows = 24;
    p->cols = 80;
}

static uint8_t *put3(uint8_t *o, uint8_t verb, uint8_t opt)
{
    *o++ = IAC;
    *o++ = verb;
    *o++ = opt;
    return o;
}

size_t telnetd_proto_hello(telnetd_proto_t *p, uint8_t *out)
{
    uint8_t *o = out;
    o = put3(o, WILL, OPT_ECHO);
    o = put3(o, WILL, OPT_SGA);
    o = put3(o, DO, OPT_NAWS);
    o = put3(o, DO, OPT_TTYPE);
    p->us |= bit(OPT_ECHO) | bit(OPT_SGA);   // on from now, whatever the client says first
    p->asked = bit(OPT_ECHO) | bit(OPT_SGA) | bit(OPT_NAWS) | bit(OPT_TTYPE);
    return (size_t)(o - out);
}

// The client's WILL or WONT.
static uint8_t *his_option(telnetd_proto_t *p, int will, uint8_t opt, uint8_t *o)
{
    int s = slot(opt);
    if (s < 0 || !options[s].client_may)
        return will ? put3(o, DONT, opt) : o;
    uint8_t b = bit(opt);
    if (will && !(p->his & b)) {
        p->his |= b;
        if (!(p->asked & b))
            o = put3(o, DO, opt);
        if (opt == OPT_TTYPE && !p->ttype_sent) {
            p->ttype_sent = 1;
            *o++ = IAC;
            *o++ = SB;
            *o++ = OPT_TTYPE;
            *o++ = TTYPE_SEND;
            *o++ = IAC;
            *o++ = SE;
        }
    } else if (!will && (p->his & b)) {
        p->his &= (uint8_t)~b;
        o = put3(o, DONT, opt);
    }
    return o;
}

// The client's DO or DONT.
static uint8_t *our_option(telnetd_proto_t *p, int doit, uint8_t opt, uint8_t *o)
{
    int s = slot(opt);
    if (s < 0 || !options[s].we_may)
        return doit ? put3(o, WONT, opt) : o;
    uint8_t b = bit(opt);
    if (doit && !(p->us & b)) {
        p->us |= b;
        o = put3(o, WILL, opt);
    } else if (!doit && (p->us & b)) {
        p->us &= (uint8_t)~b;
        o = put3(o, WONT, opt);
    }
    return o;
}

// A finished subnegotiation: TTYPE IS (the first one counts) or NAWS.
static void subnegotiation(telnetd_proto_t *p)
{
    if (p->sb_len >= 2 && p->sb[0] == OPT_TTYPE && p->sb[1] == TTYPE_IS && !p->has_term) {
        size_t n = (size_t)p->sb_len - 2;
        for (size_t i = 0; i < n; i++) {
            char c = (char)p->sb[2 + i];
            p->term[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 'a' - 'A') : c;
        }
        p->term[n] = '\0';
        p->has_term = n > 0;
    } else if (p->sb_len == 5 && p->sb[0] == OPT_NAWS) {
        int cols = p->sb[1] << 8 | p->sb[2];
        int rows = p->sb[3] << 8 | p->sb[4];
        if (cols > 0 && rows > 0) {
            p->cols = cols;
            p->rows = rows;
            p->size_changed = 1;
        }
    }
}

void telnetd_from_net(telnetd_proto_t *p, const uint8_t *in, size_t n, uint8_t *data, size_t *data_len,
                      uint8_t *reply, size_t *reply_len)
{
    uint8_t *d = data, *r = reply;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = in[i];
        switch (p->state) {
        case ST_DATA:
            if (b == IAC) {
                p->state = ST_IAC;
            } else if ((b == '\n' || b == 0) && p->after_cr) {
                p->after_cr = 0;   // CR LF and CR NUL are one Enter
            } else {
                *d++ = b;
                p->after_cr = b == '\r';
            }
            break;
        case ST_IAC:
            p->state = ST_DATA;
            p->after_cr = 0;
            if (b == IAC) {
                *d++ = IAC;
            } else if (b == CMD_IP) {
                *d++ = 0x03;
            } else if (b == CMD_EC) {
                *d++ = 0x7F;
            } else if (b == CMD_EL) {
                *d++ = 0x15;
            } else if (b >= WILL) {
                p->verb = b;
                p->state = ST_VERB;
            } else if (b == SB) {
                p->sb_len = 0;
                p->state = ST_SB;
            }   // any other command is ignored
            break;
        case ST_VERB:
            p->state = ST_DATA;
            if (p->verb == WILL || p->verb == WONT)
                r = his_option(p, p->verb == WILL, b, r);
            else
                r = our_option(p, p->verb == DO, b, r);
            break;
        case ST_SB:
            if (b == IAC)
                p->state = ST_SB_IAC;
            else if (p->sb_len < sizeof p->sb)
                p->sb[p->sb_len++] = b;
            break;
        case ST_SB_IAC:
            if (b == IAC) {
                if (p->sb_len < sizeof p->sb)
                    p->sb[p->sb_len++] = IAC;
                p->state = ST_SB;
            } else {
                subnegotiation(p);   // IAC SE, or anything else ends it
                p->state = ST_DATA;
            }
            break;
        }
    }
    *data_len = (size_t)(d - data);
    *reply_len = (size_t)(r - reply);
}

size_t telnetd_to_net(const uint8_t *in, size_t n, uint8_t *out)
{
    uint8_t *o = out;
    for (size_t i = 0; i < n; i++) {
        if (in[i] == IAC)
            *o++ = IAC;
        *o++ = in[i];
    }
    return (size_t)(o - out);
}
