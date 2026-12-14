// Host test for telnet_proto.c.
#include <stdio.h>
#include <string.h>

#include "telnet_proto.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define IAC 255
#define DONT 254
#define DO 253
#define WONT 252
#define WILL 251
#define SB 250
#define SE 240

static uint8_t data[TELNET_CHUNK], reply[TELNET_REPLY_MAX];
static size_t dlen, rlen;

static void net(telnet_t *t, const char *bytes, size_t n)
{
    telnet_from_net(t, (const uint8_t *)bytes, n, data, &dlen, reply, &rlen);
}
#define NET(t, lit) net((t), (lit), sizeof(lit) - 1)
#define REPLY_IS(lit) (rlen == sizeof(lit) - 1 && memcmp(reply, lit, rlen) == 0)
#define DATA_IS(lit) (dlen == sizeof(lit) - 1 && memcmp(data, lit, dlen) == 0)

int main(void)
{
    telnet_t t;

    // data, IAC IAC, ignored commands
    telnet_init(&t, 24, 80);
    NET(&t, "hello");
    CHECK(DATA_IS("hello") && rlen == 0);
    NET(&t, "a\xff\xff" "b");
    CHECK(DATA_IS("a\xff" "b") && rlen == 0);
    NET(&t, "x\xff\xf1y\xff\xf9z");   // NOP, GA
    CHECK(DATA_IS("xyz") && rlen == 0);

    // split commands
    NET(&t, "a\xff");
    CHECK(DATA_IS("a"));
    NET(&t, "\xfb");
    CHECK(dlen == 0 && rlen == 0);
    NET(&t, "\x03" "b");
    CHECK(DATA_IS("b") && REPLY_IS("\xff\xfd\x03"));   // WILL SGA -> DO SGA

    // ECHO: raw and back, no answer to a repeat
    telnet_init(&t, 24, 80);
    CHECK(!telnet_raw(&t));
    NET(&t, "\xff\xfb\x01");
    CHECK(REPLY_IS("\xff\xfd\x01") && telnet_raw(&t));
    NET(&t, "\xff\xfb\x01");
    CHECK(rlen == 0 && telnet_raw(&t));
    NET(&t, "\xff\xfc\x01");
    CHECK(REPLY_IS("\xff\xfe\x01") && !telnet_raw(&t));
    NET(&t, "\xff\xfc\x01");
    CHECK(rlen == 0 && !telnet_raw(&t));

    // SGA both ways, BINARY both ways
    NET(&t, "\xff\xfd\x03");
    CHECK(REPLY_IS("\xff\xfb\x03"));
    NET(&t, "\xff\xfd\x03");
    CHECK(rlen == 0);
    NET(&t, "\xff\xfb\x00");
    CHECK(REPLY_IS("\xff\xfd\x00"));
    NET(&t, "\xff\xfd\x00");
    CHECK(REPLY_IS("\xff\xfb\x00"));

    // refused: unknown options, ECHO asked of us, TTYPE/NAWS offered by the server
    telnet_init(&t, 24, 80);
    NET(&t, "\xff\xfd\x27");
    CHECK(REPLY_IS("\xff\xfc\x27"));
    NET(&t, "\xff\xfb\x27");
    CHECK(REPLY_IS("\xff\xfe\x27"));
    NET(&t, "\xff\xfd\x01");
    CHECK(REPLY_IS("\xff\xfc\x01"));
    NET(&t, "\xff\xfb\x1f");
    CHECK(REPLY_IS("\xff\xfe\x1f"));
    NET(&t, "\xff\xfe\x27\xff\xfc\x27\xff\xfe\x03\xff\xfc\x01");   // DONT/WONT of what is off
    CHECK(rlen == 0);

    // TTYPE: names in turn, the last repeated, a new cycle after off/on
    telnet_init(&t, 24, 80);
    NET(&t, "\xff\xfd\x18");
    CHECK(REPLY_IS("\xff\xfb\x18"));
    NET(&t, "\xff\xfa\x18\x01\xff\xf0");
    CHECK(REPLY_IS("\xff\xfa\x18" "\x00" "XTERM-16COLOR\xff\xf0"));
    NET(&t, "\xff\xfa\x18\x01\xff\xf0");
    CHECK(REPLY_IS("\xff\xfa\x18" "\x00" "XTERM\xff\xf0"));
    NET(&t, "\xff\xfa\x18\x01\xff\xf0");
    CHECK(REPLY_IS("\xff\xfa\x18" "\x00" "ANSI\xff\xf0"));
    NET(&t, "\xff\xfa\x18\x01\xff\xf0");
    CHECK(REPLY_IS("\xff\xfa\x18" "\x00" "ANSI\xff\xf0"));
    NET(&t, "\xff\xfe\x18");
    CHECK(REPLY_IS("\xff\xfc\x18"));
    NET(&t, "\xff\xfd\x18");
    CHECK(REPLY_IS("\xff\xfb\x18"));
    NET(&t, "\xff\xfa\x18\x01\xff\xf0");
    CHECK(REPLY_IS("\xff\xfa\x18" "\x00" "XTERM-16COLOR\xff\xf0"));
    // split inside the subnegotiation; a SEND while TTYPE is off gets nothing
    NET(&t, "\xff\xfa\x18");
    CHECK(rlen == 0);
    NET(&t, "\x01\xff");
    CHECK(rlen == 0);
    NET(&t, "\xf0");
    CHECK(REPLY_IS("\xff\xfa\x18" "\x00" "XTERM\xff\xf0"));
    NET(&t, "\xff\xfe\x18");
    NET(&t, "\xff\xfa\x18\x01\xff\xf0");
    CHECK(rlen == 0);
    NET(&t, "\xff\xfa\x99\x01\x02\x03\xff\xf0ok");   // unknown subnegotiation
    CHECK(DATA_IS("ok") && rlen == 0);

    // NAWS: 24x80, then a size with 0xFF doubled, and resizes
    telnet_init(&t, 24, 80);
    NET(&t, "\xff\xfd\x1f");
    CHECK(REPLY_IS("\xff\xfb\x1f\xff\xfa\x1f\x00\x50\x00\x18\xff\xf0"));
    uint8_t out[16];
    CHECK(telnet_resize(&t, 24, 80, out) == 0);
    size_t n;
    n = telnet_resize(&t, 24, 255, out);
    CHECK(n == 10 && memcmp(out, "\xff\xfa\x1f\x00\xff\xff\x00\x18\xff\xf0", 10) == 0);
    n = telnet_resize(&t, 300, 255, out);   // 300 = 0x012C
    CHECK(n == 10 && memcmp(out, "\xff\xfa\x1f\x00\xff\xff\x01\x2c\xff\xf0", 10) == 0);
    telnet_init(&t, 24, 80);   // NAWS not agreed: nothing
    CHECK(telnet_resize(&t, 30, 100, out) == 0);

    // CR NUL
    telnet_init(&t, 24, 80);
    NET(&t, "a\r");
    NET(&t, "\x00" "b\r\nc\r\x00\x00");
    CHECK(dlen == 6 && memcmp(data, "b\r\nc\r", 5) == 0 && data[5] == 0);
    NET(&t, "\xff\xfb\x00");   // BINARY: untouched
    NET(&t, "\r\x00");
    CHECK(dlen == 2 && data[0] == '\r' && data[1] == 0);

    // from the user
    int quit;
    uint8_t o[2 * TELNET_CHUNK];
    n = telnet_from_user((const uint8_t *)"a\xff" "b\r", 4, 1, o, &quit);
    CHECK(n == 6 && memcmp(o, "a\xff\xff" "b\r\n", 6) == 0 && !quit);
    n = telnet_from_user((const uint8_t *)"hi\n", 3, 0, o, &quit);
    CHECK(n == 4 && memcmp(o, "hi\r\n", 4) == 0 && !quit);
    n = telnet_from_user((const uint8_t *)"hi\r", 3, 0, o, &quit);   // cooked: a CR is data
    CHECK(n == 3 && !quit);
    n = telnet_from_user((const uint8_t *)"ab\x1d" "cd", 5, 1, o, &quit);
    CHECK(n == 2 && memcmp(o, "ab", 2) == 0 && quit);
    n = telnet_from_user((const uint8_t *)"\x1d", 1, 0, o, &quit);
    CHECK(n == 0 && quit);
    n = telnet_from_user((const uint8_t *)"\x03\x04\x1a", 3, 1, o, &quit);   // Ctrl-C, D, Z pass
    CHECK(n == 3 && !quit);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
