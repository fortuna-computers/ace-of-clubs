// Host test for telnetd_proto.c.
#include <stdio.h>
#include <string.h>

#include "telnetd_proto.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static uint8_t data[TELNETD_CHUNK], reply[TELNETD_REPLY_MAX];
static size_t dlen, rlen;

static void net(telnetd_proto_t *p, const char *bytes, size_t n)
{
    telnetd_from_net(p, (const uint8_t *)bytes, n, data, &dlen, reply, &rlen);
}
#define NET(p, lit) net((p), (lit), sizeof(lit) - 1)
#define REPLY_IS(lit) (rlen == sizeof(lit) - 1 && memcmp(reply, lit, rlen) == 0)
#define DATA_IS(lit) (dlen == sizeof(lit) - 1 && memcmp(data, lit, dlen) == 0)

int main(void)
{
    telnetd_proto_t p;
    uint8_t hello[TELNETD_HELLO_MAX];

    // hello: WILL ECHO, WILL SGA, DO NAWS, DO TTYPE
    telnetd_proto_init(&p);
    CHECK(telnetd_proto_hello(&p, hello) == 12);
    CHECK(memcmp(hello, "\xff\xfb\x01\xff\xfb\x03\xff\xfd\x1f\xff\xfd\x18", 12) == 0);
    CHECK(p.rows == 24 && p.cols == 80 && !p.has_term && !p.size_changed);

    // the client's answers to our requests get no reply (no loops)
    NET(&p, "\xff\xfd\x01\xff\xfd\x03");   // DO ECHO, DO SGA
    CHECK(dlen == 0 && rlen == 0);
    NET(&p, "\xff\xfb\x1f");               // WILL NAWS
    CHECK(dlen == 0 && rlen == 0);

    // WILL TTYPE -> SEND, once; a repeat gets nothing
    NET(&p, "\xff\xfb\x18");
    CHECK(REPLY_IS("\xff\xfa\x18\x01\xff\xf0"));
    NET(&p, "\xff\xfb\x18");
    CHECK(rlen == 0);

    // IS answer: lowercased, first one counts
    NET(&p, "\xff\xfa\x18\x00XTERM-16Color\xff\xf0");
    CHECK(p.has_term && strcmp(p.term, "xterm-16color") == 0);
    NET(&p, "\xff\xfa\x18\x00" "ANSI\xff\xf0");
    CHECK(strcmp(p.term, "xterm-16color") == 0);

    // a long name is cut at 31 bytes
    telnetd_proto_init(&p);
    NET(&p, "\xff\xfa\x18\x00" "abcdefghijklmnopqrstuvwxyz0123456789ABCDEF\xff\xf0");
    CHECK(strlen(p.term) == TELNETD_TERM_MAX && memcmp(p.term, "abcdefghijklmnopqrstuvwxyz01234", 31) == 0);

    // NAWS, with an IAC-doubled 255 inside, and split across two feeds
    telnetd_proto_init(&p);
    NET(&p, "\xff\xfa\x1f\x00\x78\x00\x28\xff\xf0");
    CHECK(p.cols == 120 && p.rows == 40 && p.size_changed);
    p.size_changed = 0;
    NET(&p, "\xff\xfa\x1f\x00\xff\xff\x00");   // cols 255 (doubled), rows high byte...
    CHECK(!p.size_changed);
    NET(&p, "\x19\xff\xf0");                   // ...rows 25
    CHECK(p.cols == 255 && p.rows == 25 && p.size_changed);
    p.size_changed = 0;
    NET(&p, "\xff\xfa\x1f\x00\x00\x00\x18\xff\xf0");   // width 0: ignored
    CHECK(!p.size_changed && p.cols == 255);

    // BINARY: DO -> WILL once, WILL -> DO once
    telnetd_proto_init(&p);
    NET(&p, "\xff\xfd\x00");
    CHECK(REPLY_IS("\xff\xfb\x00"));
    NET(&p, "\xff\xfd\x00");
    CHECK(rlen == 0);
    NET(&p, "\xff\xfb\x00");
    CHECK(REPLY_IS("\xff\xfd\x00"));
    NET(&p, "\xff\xfb\x00");
    CHECK(rlen == 0);

    // unknown options are refused; WONT/DONT of what was never on is silent
    NET(&p, "\xff\xfd\x2a");
    CHECK(REPLY_IS("\xff\xfc\x2a"));
    NET(&p, "\xff\xfb\x2a");
    CHECK(REPLY_IS("\xff\xfe\x2a"));
    NET(&p, "\xff\xfe\x2a\xff\xfc\x2a");
    CHECK(rlen == 0);
    NET(&p, "\xff\xfb\x01");   // WILL ECHO from a client: refused
    CHECK(REPLY_IS("\xff\xfe\x01"));

    // DONT of an option we turned on is acknowledged
    telnetd_proto_init(&p);
    telnetd_proto_hello(&p, hello);
    NET(&p, "\xff\xfe\x01");
    CHECK(REPLY_IS("\xff\xfc\x01"));
    NET(&p, "\xff\xfe\x01");
    CHECK(rlen == 0);

    // data: CR LF, CR NUL and a lone CR all give one CR
    telnetd_proto_init(&p);
    NET(&p, "ab\r\ncd\r" "\x00" "ef\rgh");
    CHECK(DATA_IS("ab\rcd\ref\rgh"));
    // at a chunk boundary
    NET(&p, "x\r");
    CHECK(DATA_IS("x\r"));
    NET(&p, "\ny");
    CHECK(DATA_IS("y"));
    NET(&p, "\r");
    NET(&p, "\x00z");
    CHECK(DATA_IS("z"));
    // a plain LF stays
    NET(&p, "a\nb");
    CHECK(DATA_IS("a\nb"));
    // IAC IAC, and commands in the middle of data
    NET(&p, "a\xff\xff" "b");
    CHECK(DATA_IS("a\xff" "b"));
    NET(&p, "a\xff\xf4" "b");   // IP
    CHECK(DATA_IS("a\x03" "b"));
    NET(&p, "\xff\xf7\xff\xf8");   // EC, EL
    CHECK(DATA_IS("\x7f\x15"));
    NET(&p, "x\xff\xf1y\xff\xf9z");   // NOP, GA
    CHECK(DATA_IS("xyz") && rlen == 0);
    // a command split across feeds
    NET(&p, "a\xff");
    NET(&p, "\xf4");
    CHECK(DATA_IS("\x03"));

    // to_net
    uint8_t o[16];
    CHECK(telnetd_to_net((const uint8_t *)"a\xff" "b\r\n", 5, o) == 6 && memcmp(o, "a\xff\xff" "b\r\n", 6) == 0);
    CHECK(telnetd_to_net((const uint8_t *)"", 0, o) == 0);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
