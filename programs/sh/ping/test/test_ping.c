// Host test for ping_icmp.c.
#include <stdio.h>
#include <string.h>

#include "ping_icmp.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// A reply as a raw IPv4 socket delivers it: IP header (ihl words), then ICMP.
static size_t ipv4_reply(uint8_t *pkt, int ihl, int ttl, uint16_t id, uint16_t seq, size_t data)
{
    memset(pkt, 0, 2000);
    pkt[0] = (uint8_t)(0x40 | ihl);
    pkt[8] = (uint8_t)ttl;
    size_t off = (size_t)ihl * 4;
    size_t n = ping_build_request(pkt + off, 0, id, seq, data);
    pkt[off] = 0;   // echo reply
    return off + n;
}

static void test_checksum(void)
{
    // RFC 1071 example: 00 01 f2 03 f4 f5 f6 f7 -> sum ddf2, checksum 220d
    const uint8_t rfc[] = { 0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7 };
    CHECK(ping_checksum(rfc, sizeof rfc) == 0x220d);
    const uint8_t odd[] = { 0x12, 0x34, 0x56 };   // 0x1234 + 0x5600 = 0x6834
    CHECK(ping_checksum(odd, 3) == (uint16_t)~0x6834);
    const uint8_t zero[4] = { 0 };
    CHECK(ping_checksum(zero, 4) == 0xffff);
    const uint8_t ones[4] = { 0xff, 0xff, 0xff, 0xff };
    CHECK(ping_checksum(ones, 4) == 0);
    CHECK(ping_checksum(zero, 0) == 0xffff);
}

static void test_build(void)
{
    static uint8_t buf[PING_ICMP_HEADER + PING_DATA_MAX];
    size_t sizes[] = { 0, 56, PING_DATA_MAX };
    for (int i = 0; i < 3; i++) {
        size_t n = ping_build_request(buf, 0, 0x1234, 0xabcd, sizes[i]);
        CHECK(n == PING_ICMP_HEADER + sizes[i]);
        CHECK(buf[0] == 8 && buf[1] == 0);
        CHECK(buf[4] == 0x12 && buf[5] == 0x34 && buf[6] == 0xab && buf[7] == 0xcd);
        CHECK(ping_checksum(buf, n) == 0);   // verifies to zero
        if (sizes[i] > 3)
            CHECK(buf[PING_ICMP_HEADER + 3] == 3);
    }
    size_t n = ping_build_request(buf, 1, 7, 1, 56);
    CHECK(buf[0] == 128 && buf[2] == 0 && buf[3] == 0 && n == 64);
}

static void test_parse_v4(void)
{
    static uint8_t pkt[2000];
    ping_reply_t r;
    size_t n = ipv4_reply(pkt, 5, 64, 0x42, 9, 56);
    CHECK(ping_parse(pkt, n, 0, 0x42, &r) == 1);
    CHECK(r.seq == 9 && r.ttl == 64 && r.icmp_len == 64 && r.payload_ok);
    n = ipv4_reply(pkt, 7, 55, 0x42, 300, 0);   // IP options
    CHECK(ping_parse(pkt, n, 0, 0x42, &r) == 1 && r.ttl == 55 && r.seq == 300 && r.icmp_len == 8);
    n = ipv4_reply(pkt, 5, 64, 0x42, 1, 10);
    CHECK(ping_parse(pkt, n, 0, 0x43, &r) == 0);   // someone else's
    pkt[20] = 8;                                    // our own request
    CHECK(ping_parse(pkt, n, 0, 0x42, &r) == 0);
    pkt[20] = 3;                                    // destination unreachable
    CHECK(ping_parse(pkt, n, 0, 0x42, &r) == 0);
    pkt[20] = 0;
    pkt[28 + 4] ^= 0xff;                            // corrupted data
    CHECK(ping_parse(pkt, n, 0, 0x42, &r) == 1 && !r.payload_ok);
    // short packets
    CHECK(ping_parse(pkt, 0, 0, 0x42, &r) == 0);
    CHECK(ping_parse(pkt, 19, 0, 0x42, &r) == 0);
    CHECK(ping_parse(pkt, 20, 0, 0x42, &r) == 0);
    CHECK(ping_parse(pkt, 27, 0, 0x42, &r) == 0);
    pkt[0] = 0x4f;                                  // IHL 15 > length
    CHECK(ping_parse(pkt, 40, 0, 0x42, &r) == 0);
    pkt[0] = 0x44;                                  // IHL 4 < 5
    CHECK(ping_parse(pkt, n, 0, 0x42, &r) == 0);
    pkt[0] = 0x65;                                  // not IPv4
    CHECK(ping_parse(pkt, n, 0, 0x42, &r) == 0);
}

static void test_parse_v6(void)
{
    uint8_t pkt[64];
    ping_reply_t r;
    size_t n = ping_build_request(pkt, 1, 5, 2, 56);
    CHECK(ping_parse(pkt, n, 1, 5, &r) == 0);   // 128: our own request
    pkt[0] = 129;
    CHECK(ping_parse(pkt, n, 1, 5, &r) == 1 && r.seq == 2 && r.ttl == -1 && r.payload_ok);
    uint8_t with_header[40 + 64] = { 0x60, 0, 0, 0, 0, 64, 58, 61 };
    memcpy(with_header + 40, pkt, n);
    CHECK(ping_parse(with_header, 40 + n, 1, 5, &r) == 1 && r.seq == 2 && r.ttl == 61);
    CHECK(ping_parse(pkt, 7, 1, 5, &r) == 0);
    CHECK(ping_parse(pkt, n, 1, 6, &r) == 0);
}

static void test_stats(void)
{
    char buf[200];
    ping_stats_t s;
    memset(&s, 0, sizeof s);
    CHECK(strcmp(ping_stats_text(&s, buf, sizeof buf), "0 packets transmitted, 0 received, 0% packet loss") == 0);
    s.sent = 3;
    CHECK(strcmp(ping_stats_text(&s, buf, sizeof buf), "3 packets transmitted, 0 received, 100% packet loss") == 0);
    ping_stats_reply(&s, 1500);
    ping_stats_reply(&s, 500);
    CHECK(strcmp(ping_stats_text(&s, buf, sizeof buf),
                 "3 packets transmitted, 2 received, 33% packet loss\n"
                 "round-trip min/avg/max = 0.500/1.000/1.500 ms") == 0);
    char t[24];
    CHECK(strcmp(ping_ms_text(12345, t, sizeof t), "12.345") == 0);
    CHECK(strcmp(ping_ms_text(7, t, sizeof t), "0.007") == 0);
}

int main(void)
{
    test_checksum();
    test_build();
    test_parse_v4();
    test_parse_v6();
    test_stats();
    printf("test_ping: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
