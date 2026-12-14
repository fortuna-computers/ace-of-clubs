// Telnet protocol state machine (task 8.9); see telnet_proto.h.
#include "telnet_proto.h"

#include <string.h>

enum { IAC = 255, DONT = 254, DO = 253, WONT = 252, WILL = 251, SB = 250, SE = 240 };
enum { OPT_BINARY = 0, OPT_ECHO = 1, OPT_SGA = 3, OPT_TTYPE = 24, OPT_NAWS = 31 };
enum { TTYPE_IS = 0, TTYPE_SEND = 1 };
enum { ST_DATA, ST_IAC, ST_VERB, ST_SB, ST_SB_IAC };

// The options we know, in the order of the his/us bits. What each side may do.
static const struct {
    uint8_t opt;
    uint8_t server_may;   // we accept WILL
    uint8_t we_may;       // we accept DO
} options[] = {
    { OPT_BINARY, 1, 1 }, { OPT_ECHO, 1, 0 }, { OPT_SGA, 1, 1 }, { OPT_TTYPE, 0, 1 }, { OPT_NAWS, 0, 1 },
};
#define NOPTIONS (sizeof options / sizeof options[0])

static const char *const ttype_names[] = { "XTERM-16COLOR", "XTERM", "ANSI" };
#define NTTYPES (sizeof ttype_names / sizeof ttype_names[0])

static int slot(uint8_t opt)
{
    for (size_t i = 0; i < NOPTIONS; i++)
        if (options[i].opt == opt)
            return (int)i;
    return -1;
}

void telnet_init(telnet_t *t, int rows, int cols)
{
    memset(t, 0, sizeof *t);
    t->rows = rows;
    t->cols = cols;
}

int telnet_raw(const telnet_t *t)
{
    return (t->his >> slot(OPT_ECHO)) & 1;
}

static uint8_t *put3(uint8_t *p, uint8_t verb, uint8_t opt)
{
    *p++ = IAC;
    *p++ = verb;
    *p++ = opt;
    return p;
}

static uint8_t *put_escaped(uint8_t *p, uint8_t b)
{
    if (b == IAC)
        *p++ = IAC;
    *p++ = b;
    return p;
}

static uint8_t *put_naws(uint8_t *p, int rows, int cols)
{
    *p++ = IAC;
    *p++ = SB;
    *p++ = OPT_NAWS;
    p = put_escaped(p, (uint8_t)(cols >> 8));
    p = put_escaped(p, (uint8_t)cols);
    p = put_escaped(p, (uint8_t)(rows >> 8));
    p = put_escaped(p, (uint8_t)rows);
    *p++ = IAC;
    *p++ = SE;
    return p;
}

// The server's WILL or WONT.
static uint8_t *his_option(telnet_t *t, uint8_t will, uint8_t opt, uint8_t *p)
{
    int s = slot(opt);
    if (s < 0 || !options[s].server_may)
        return will ? put3(p, DONT, opt) : p;
    uint8_t bit = (uint8_t)(1u << s);
    if (will && !(t->his & bit)) {
        t->his |= bit;
        return put3(p, DO, opt);
    }
    if (!will && (t->his & bit)) {
        t->his &= (uint8_t)~bit;
        return put3(p, DONT, opt);
    }
    return p;
}

// The server's DO or DONT.
static uint8_t *our_option(telnet_t *t, uint8_t doit, uint8_t opt, uint8_t *p)
{
    int s = slot(opt);
    if (s < 0 || !options[s].we_may)
        return doit ? put3(p, WONT, opt) : p;
    uint8_t bit = (uint8_t)(1u << s);
    if (doit && !(t->us & bit)) {
        t->us |= bit;
        p = put3(p, WILL, opt);
        if (opt == OPT_TTYPE)
            t->ttype_next = 0;
        if (opt == OPT_NAWS)
            p = put_naws(p, t->rows, t->cols);
    } else if (!doit && (t->us & bit)) {
        t->us &= (uint8_t)~bit;
        p = put3(p, WONT, opt);
    }
    return p;
}

// A finished subnegotiation. Only TTYPE SEND is answered, one name per ask,
// the last one again past the end (RFC 1091).
static uint8_t *subnegotiation(telnet_t *t, uint8_t *p)
{
    if (t->sb_len < 2 || t->sb[0] != OPT_TTYPE || t->sb[1] != TTYPE_SEND || !(t->us & (1u << slot(OPT_TTYPE))))
        return p;
    const char *name = ttype_names[t->ttype_next];
    if (t->ttype_next < NTTYPES - 1)
        t->ttype_next++;
    *p++ = IAC;
    *p++ = SB;
    *p++ = OPT_TTYPE;
    *p++ = TTYPE_IS;
    for (; *name; name++)
        *p++ = (uint8_t)*name;
    *p++ = IAC;
    *p++ = SE;
    return p;
}

void telnet_from_net(telnet_t *t, const uint8_t *in, size_t n, uint8_t *data, size_t *data_len, uint8_t *reply,
                     size_t *reply_len)
{
    uint8_t *d = data, *r = reply;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = in[i];
        switch (t->state) {
        case ST_DATA:
            if (b == IAC) {
                t->state = ST_IAC;
            } else if (b == 0 && t->after_cr && !((t->his >> slot(OPT_BINARY)) & 1)) {
                t->after_cr = 0;   // CR NUL is a bare CR
            } else {
                *d++ = b;
                t->after_cr = b == '\r';
            }
            break;
        case ST_IAC:
            t->state = ST_DATA;
            if (b == IAC) {
                *d++ = IAC;
                t->after_cr = 0;
            } else if (b >= WILL) {
                t->verb = b;
                t->state = ST_VERB;
            } else if (b == SB) {
                t->sb_len = 0;
                t->state = ST_SB;
            }   // any other command is ignored
            break;
        case ST_VERB:
            t->state = ST_DATA;
            if (t->verb == WILL || t->verb == WONT)
                r = his_option(t, t->verb == WILL, b, r);
            else
                r = our_option(t, t->verb == DO, b, r);
            break;
        case ST_SB:
            if (b == IAC)
                t->state = ST_SB_IAC;
            else if (t->sb_len < sizeof t->sb)
                t->sb[t->sb_len++] = b;
            break;
        case ST_SB_IAC:
            if (b == IAC) {
                if (t->sb_len < sizeof t->sb)
                    t->sb[t->sb_len++] = IAC;
                t->state = ST_SB;
            } else {
                r = subnegotiation(t, r);   // IAC SE, or anything else ends it
                t->state = ST_DATA;
            }
            break;
        }
    }
    *data_len = (size_t)(d - data);
    *reply_len = (size_t)(r - reply);
}

size_t telnet_from_user(const uint8_t *in, size_t n, int raw, uint8_t *out, int *quit)
{
    uint8_t *p = out;
    *quit = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = in[i];
        if (b == TELNET_QUIT_KEY) {
            *quit = 1;
            break;
        }
        if (b == IAC) {
            *p++ = IAC;
            *p++ = IAC;
        } else if (b == (raw ? '\r' : '\n')) {
            *p++ = '\r';
            *p++ = '\n';
        } else {
            *p++ = b;
        }
    }
    return (size_t)(p - out);
}

size_t telnet_resize(telnet_t *t, int rows, int cols, uint8_t *out)
{
    int changed = rows != t->rows || cols != t->cols;
    t->rows = rows;
    t->cols = cols;
    if (!changed || !(t->us & (1u << slot(OPT_NAWS))))
        return 0;
    return (size_t)(put_naws(out, rows, cols) - out);
}
